#pragma once
#include <QAbstractListModel>
#include <QVariantList>
class MessageModel:public QAbstractListModel {
    Q_OBJECT
public:
    enum { EntryRole=Qt::UserRole+1 };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent={})const override{return parent.isValid()?0:m_rows.size();}
    QVariant data(const QModelIndex &index,int role=Qt::DisplayRole)const override;
    QHash<int,QByteArray> roleNames()const override{return {{EntryRole,"entry"}};}
    const QVariantList &rows()const{return m_rows;}
    auto begin()const{return m_rows.cbegin();}
    auto end()const{return m_rows.cend();}
    qsizetype size()const{return m_rows.size();}
    QVariant at(qsizetype i)const{return m_rows.at(i);}
    void append(QVariantMap row);
    void replace(int index,QVariantMap row);
    void removeFirst();
    void clear();
    // Update keyed lists without resetting delegates or scroll position.
    void syncById(const QVariantList &rows);
    Q_INVOKABLE int indexOfKey(const QString &key)const;
private:
    QVariantList m_rows;
    quint64 m_nextId=0;
};
