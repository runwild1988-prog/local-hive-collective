#include "replyformat.h"
#include <QTextDocument>
#include <QTextCursor>
#include <QTextBlock>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QImage>
#include <QRegularExpression>
#include <QTextList>
#include <QUrl>
#include <md4c.h>
#include <cstdint>

namespace {
class NoResources final: public QTextDocument {
protected:
    QVariant loadResource(int, const QUrl &) override {
        // A valid, inert result prevents parent/default-provider fallback as well
        // as the base implementation's local-file loading. Never call the base.
        QImage empty(1,1,QImage::Format_ARGB32_Premultiplied);empty.fill(Qt::transparent);
        return empty;
    }
};
struct LinkKinds {
    QByteArray source;
    struct Link {QString href;bool bare;};
    QList<Link> links;
    static int block(MD_BLOCKTYPE,void*,void*){return 0;}
    static int leave(MD_SPANTYPE,void*,void*){return 0;}
    static int text(MD_TEXTTYPE,const MD_CHAR*,MD_SIZE,void*){return 0;}
    static int span(MD_SPANTYPE kind,void *detail,void *data){
        if(kind!=MD_SPAN_A)return 0;
        auto &self=*static_cast<LinkKinds*>(data);const auto &link=*static_cast<MD_SPAN_A_DETAIL*>(detail);
        const auto start=reinterpret_cast<uintptr_t>(self.source.constData()),at=reinterpret_cast<uintptr_t>(link.href.text);
        const bool inSource=at>=start && at-start<quintptr(self.source.size());
        const bool angle=inSource && at>start && self.source.at(at-start-1)=='<';
        self.links.append({QString::fromUtf8(link.href.text,link.href.size),bool(link.is_autolink)&&inSource&&!angle});
        return 0;
    }
};
struct Replacement { int position,length; QString text; QTextCharFormat format; };
bool publicPicture(const QString &path) {
    static const QRegularExpression exact("\\A/api/image/normal/[0-9a-f]{32}-[1-4]\\z");
    return exact.match(path).hasMatch();
}
}
QString ReplyFormat::httpLink(const QString &source) {
    if(source.size()>4096)return {};
    const auto decoded=QUrl::fromPercentEncoding(source.toUtf8());
    for(auto c:decoded)if(c.category()==QChar::Other_Control||c.category()==QChar::Other_Format)return {};
    QUrl url(source,QUrl::StrictMode);
    if(!url.isValid()||(url.scheme()!="http"&&url.scheme()!="https")||url.host().isEmpty()||!url.userInfo().isEmpty())return {};
    return QString::fromLatin1(url.toEncoded(QUrl::FullyEncoded));
}
QString ReplyFormat::render(const QString &source,const QSet<QString> &loadedPictures) {
    if(source.size()>32000)return {}; // Long replies remain complete, selectable plain text.
    // Qt loses an outer destination on linked images. Preserve all original words
    // and URLs instead of presenting a lossy conversion (also conservative in code).
    static const QRegularExpression linkedImage("\\[\\s*!\\[");
    if(linkedImage.match(source).hasMatch())return {};
    NoResources doc;doc.setUndoRedoEnabled(false);
    QFont font;font.setPixelSize(16);doc.setDefaultFont(font);
    // Qt forwards these bits to its MD4C parser. 0x8000 is MD_FLAG_HARD_SOFT_BREAKS.
    // Verify support at runtime; a changed parser must fall back without losing lines.
    const auto flags=QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub)|QTextDocument::MarkdownNoHTML|static_cast<QTextDocument::MarkdownFeature>(0x8000);
    static const bool keepsLines=[flags]{NoResources probe;probe.setMarkdown("first\nsecond",flags);return probe.toPlainText()=="first\nsecond";}();
    if(!keepsLines)return {};
    doc.setMarkdown(source,flags);
    // Qt inserts paragraph breaks for Markdown soft breaks. Compare its normal
    // parse to locate only those breaks, then use in-paragraph line separators.
    // All other characters must match; unfamiliar parser behavior stays plain.
    NoResources normal;normal.setMarkdown(source,flags & ~QTextDocument::MarkdownFeatures(0x8000));
    const auto regular=normal.toRawText(),hard=doc.toRawText();
    if(regular.size()!=hard.size())return {};
    QList<int> softBreaks;
    for(int i=0;i<hard.size();++i)if(regular[i]!=hard[i]){
        if(regular[i]==QChar(' ')&&hard[i]==QChar::ParagraphSeparator)softBreaks.append(i);
        else return {};
    }
    for(auto i=softBreaks.crbegin();i!=softBreaks.crend();++i){
        // An insertion with no explicit format borrows the next character's
        // anchor. Only preserve a link across the break if the original normal
        // parse puts the space inside that same link on both sides.
        auto characterFormat=[&normal](int position){QTextCursor c(&normal);c.setPosition(position);c.setPosition(position+1,QTextCursor::KeepAnchor);return c.charFormat();};
        QTextCharFormat separator;
        const auto original=characterFormat(*i);const auto href=original.anchorHref();
        if(!href.isEmpty() && *i>0 && *i+1<regular.size() && characterFormat(*i-1).anchorHref()==href && characterFormat(*i+1).anchorHref()==href)separator=original;
        QTextCursor cursor(&doc);cursor.setPosition(*i);cursor.setPosition(*i+1,QTextCursor::KeepAnchor);cursor.insertText(QString(QChar::LineSeparator),separator);
    }
    // Parser metadata distinguishes bare URLs from explicit Markdown links:
    // punctuation in an explicit destination must never be silently changed.
    LinkKinds linkKinds;linkKinds.source=source.toUtf8();
    MD_PARSER parser{};parser.flags=unsigned(flags);parser.enter_block=LinkKinds::block;parser.leave_block=LinkKinds::block;
    parser.enter_span=LinkKinds::span;parser.leave_span=LinkKinds::leave;parser.text=LinkKinds::text;
    if(md_parse(linkKinds.source.constData(),linkKinds.source.size(),&parser,&linkKinds)!=0)linkKinds.links.clear();
    int linkIndex=0;
    QList<Replacement> changes;
    for(auto block=doc.begin();block.isValid();block=block.next()) {
        for(auto it=block.begin();!it.atEnd();++it) {
            const auto fragment=it.fragment();if(!fragment.isValid())continue;
            auto format=fragment.charFormat();
            if(format.isImageFormat()) {
                const auto image=format.toImageFormat();const auto path=image.name();
                const auto alt=image.stringProperty(QTextFormat::ImageAltText);
                const auto title=image.stringProperty(QTextFormat::ImageTitle);
                QString text=alt;
                if(!title.isEmpty()&&title!=alt)text+=(text.isEmpty()?"":" — ")+title;
                // Only a validated public card with decoded pixels can suppress its exact URL.
                if(!publicPicture(path)||!loadedPictures.contains(path))text+=" ("+path+")";
                const auto outerLink=format.anchorHref();
                if(!outerLink.isEmpty()&&outerLink!=path)text+=" ("+outerLink+")";
                format=QTextCharFormat();
                changes.append({fragment.position(),fragment.length(),text,format});
            } else if(format.isAnchor()) {
                // Only HTTP(S) anchors survive; opening still requires a separate native confirmation.
                auto destination=format.anchorHref();
                format.setAnchor(false);format.clearProperty(QTextFormat::AnchorHref);format.clearProperty(QTextFormat::AnchorName);
                format.clearProperty(QTextFormat::ForegroundBrush);format.setFontUnderline(false);
                QString text=fragment.text();
                auto next=it;++next;
                const bool continues=!next.atEnd()&&next.fragment().charFormat().anchorHref()==destination;
                QString suffix;
                if(linkIndex<linkKinds.links.size()&&linkKinds.links[linkIndex].href==destination){
                    if(linkKinds.links[linkIndex].bare && !continues && text==destination){
                        while(destination.endsWith('.')){destination.chop(1);text.chop(1);suffix.prepend('.');}
                    }
                    if(!continues)++linkIndex;
                }else linkIndex=linkKinds.links.size();
                const bool sameEmail=destination.startsWith("mailto:")&&text==destination.mid(7);
                if(!continues&&!destination.isEmpty()&&text!=destination&&!sameEmail)text+=" ("+destination+")";
                const auto safeLink=httpLink(destination);
                if(!safeLink.isEmpty()){format.setAnchor(true);format.setAnchorHref(safeLink);format.setFontUnderline(true);}
                changes.append({fragment.position(),fragment.length()-int(suffix.size()),text,format});
                if(!suffix.isEmpty())changes.append({fragment.position()+fragment.length()-int(suffix.size()),int(suffix.size()),suffix,QTextCharFormat()});
            }
        }
    }
    for(auto it=changes.crbegin();it!=changes.crend();++it){
        QTextCursor cursor(&doc);cursor.setPosition(it->position);cursor.setPosition(it->position+it->length,QTextCursor::KeepAnchor);
        cursor.insertText(it->text,it->format);
    }
    for(auto block=doc.begin();block.isValid();block=block.next()) {
        auto style=block.blockFormat();const int heading=style.headingLevel();
        const bool code=style.hasProperty(QTextFormat::BlockCodeFence)||style.hasProperty(QTextFormat::BlockCodeLanguage)||style.nonBreakableLines();
        const bool quote=style.intProperty(QTextFormat::BlockQuoteLevel)>0;
        auto codeBlock=[](const QTextBlock &b){const auto f=b.blockFormat();return b.isValid()&&(f.hasProperty(QTextFormat::BlockCodeFence)||f.hasProperty(QTextFormat::BlockCodeLanguage)||f.nonBreakableLines());};
        style.setTopMargin(code?(codeBlock(block.previous())?0:8):heading?14:block.textList()?3:8);
        style.setBottomMargin(code?(codeBlock(block.next())?0:8):heading?8:block.textList()?3:8);
        if(code||quote){style.setLeftMargin(16);style.setRightMargin(12);style.setBackground(QColor(128,128,128,32));}
        QTextCursor cursor(block);cursor.setBlockFormat(style);
        if(heading){cursor.select(QTextCursor::BlockUnderCursor);QTextCharFormat title;title.setProperty(QTextFormat::FontPixelSize,heading==1?22:heading==2?20:18);title.setFontWeight(QFont::DemiBold);cursor.mergeCharFormat(title);}
        if(quote){cursor.select(QTextCursor::BlockUnderCursor);QTextCharFormat quoted;quoted.setFontItalic(true);cursor.mergeCharFormat(quoted);}
    }
    // HTML is produced only by Qt from the inert document, never accepted from a reply.
    return doc.toHtml();
}
