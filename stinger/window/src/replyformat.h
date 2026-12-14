#pragma once
#include <QString>
#include <QSet>

namespace ReplyFormat {
// Empty means use the original plain text (bounded formatting work).
QString httpLink(const QString &source);
QString render(const QString &source, const QSet<QString> &loadedPictures = {});
}
