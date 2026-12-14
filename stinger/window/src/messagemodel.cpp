#include "messagemodel.h"
#include <QSet>
QVariant MessageModel::data(const QModelIndex &index,int role)const{
    if(!index.isValid()||index.row()<0||index.row()>=m_rows.size()||role!=EntryRole)return {};
    return m_rows.at(index.row());
}
void MessageModel::append(QVariantMap row){
    row["rowKey"]=QString::number(++m_nextId);
    const int pos=m_rows.size();beginInsertRows({},pos,pos);m_rows.append(row);endInsertRows();
}
void MessageModel::replace(int pos,QVariantMap row){
    if(pos<0||pos>=m_rows.size())return;
    row["rowKey"]=m_rows.at(pos).toMap().value("rowKey");
    if(m_rows.at(pos).toMap()==row)return;
    m_rows[pos]=row;emit dataChanged(index(pos),index(pos),{EntryRole});
}
void MessageModel::removeFirst(){
    if(m_rows.isEmpty())return;
    beginRemoveRows({},0,0);m_rows.removeFirst();endRemoveRows();
}
void MessageModel::clear(){
    if(m_rows.isEmpty())return;
    beginRemoveRows({},0,m_rows.size()-1);m_rows.clear();endRemoveRows();
}
int MessageModel::indexOfKey(const QString &key)const{
    for(int i=0;i<m_rows.size();++i)if(m_rows.at(i).toMap().value("rowKey").toString()==key)return i;
    return -1;
}

void MessageModel::syncById(const QVariantList &rows){
    QVariantList next;QSet<QString> ids;
    for(const auto &value:rows){
        const auto row=value.toMap();const auto id=row.value("id").toString();
        if(id.isEmpty()||ids.contains(id))continue;
        ids.insert(id);next.append(row);
    }
    for(int i=m_rows.size()-1;i>=0;--i){
        if(ids.contains(m_rows[i].toMap().value("id").toString()))continue;
        beginRemoveRows({},i,i);m_rows.removeAt(i);endRemoveRows();
    }
    for(int i=0;i<next.size();++i){
        auto row=next[i].toMap();const auto id=row.value("id").toString();int found=i;
        while(found<m_rows.size()&&m_rows[found].toMap().value("id").toString()!=id)++found;
        if(found==m_rows.size()){
            row["rowKey"]=QString::number(++m_nextId);
            beginInsertRows({},i,i);m_rows.insert(i,row);endInsertRows();
        }else{
            if(found!=i){beginMoveRows({},found,found,{},i);m_rows.move(found,i);endMoveRows();}
            replace(i,row);
        }
    }
}
