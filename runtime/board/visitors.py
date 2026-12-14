"""Owner-created temporary integration rooms. Never merge or copy source histories."""
import json
import time
import identity


def setup(db):
    db.execute('CREATE TABLE IF NOT EXISTS visitor_rooms(room TEXT PRIMARY KEY,sources TEXT NOT NULL,expires REAL NOT NULL,closed REAL)')


def info(db,room):
    if not db.execute("SELECT 1 FROM sqlite_master WHERE name='visitor_rooms'").fetchone():return None
    row=db.execute('SELECT sources,expires,closed FROM visitor_rooms WHERE room=?',(room,)).fetchone()
    if not row:return None
    return dict(sources=json.loads(row[0]),expires=row[1],closed=row[2],active=row[2] is None and row[1]>time.time())


def check_access(db,room):
    visit=info(db,room)
    if visit and not visit['active']:raise ValueError('This visitor pass has ended. Ask the owner for a new integration room.')


def retire(db,room,now):
    db.execute('UPDATE visitor_rooms SET closed=? WHERE room=? AND closed IS NULL',(now,room))
    db.execute('UPDATE groupsettings SET enabled=0 WHERE room=?',(room,))
    db.execute('UPDATE members SET active=0,secret=NULL WHERE room=? AND id!=?',(room,identity.owner_id(db)))
    db.execute("UPDATE deliveries SET state='cancelled',detail='Visitor pass ended' WHERE room=? AND state IN ('queued','sending','waiting','unconfirmed')",(room,))
    db.execute("UPDATE turns SET state='cancelled',detail='Visitor pass ended' WHERE room=? AND state IN ('queued','running')",(room,))


def expire(db):
    if not db.execute("SELECT 1 FROM sqlite_master WHERE name='visitor_rooms'").fetchone():return
    now=time.time()
    for room, in db.execute('SELECT room FROM visitor_rooms WHERE closed IS NULL AND expires<=?',(now,)).fetchall():
        retire(db,room,now)


def create(db,state,data):
    import groups
    import directory
    if not isinstance(data,dict):raise ValueError('Choose groups, a name and a duration')
    rooms=data.get('rooms');hours=data.get('hours',24)
    if not isinstance(rooms,list) or not 2<=len(rooms)<=8 or any(not isinstance(r,str) for r in rooms) or len(set(rooms))!=len(rooms):
        raise ValueError('Choose two to eight different groups')
    if type(hours) is not int or not 1<=hours<=168:raise ValueError('Choose 1–168 hours')
    routes=[]
    for room in rooms:
        if not db.execute('SELECT 1 FROM rooms WHERE id=?',(room,)).fetchone():raise ValueError('A source group no longer exists')
        if info(db,room):raise ValueError('Choose original groups, not another visitor room')
        routes.extend(r['route'] for r in directory.connections(db,room)
                      if db.execute('SELECT 1 FROM members WHERE room=? AND id=? AND active=1',(room,r['person'])).fetchone())
    routes=list(dict.fromkeys(routes))
    if not routes:raise ValueError('These groups have no existing chats connected. Connect chats first.')
    if len(routes)>100:raise ValueError('Choose groups with at most 100 connected chats')
    name=data.get('name','')
    if not isinstance(name,str) or not name.strip():raise ValueError('Name the integration room')
    return groups.configure(db,state,None,dict(name=name,providers=[],existing=routes,enabled=True,maxturns=3,
        refresh=groups.refresh_seconds(db)),new=True,visitor=dict(sources=rooms,expires=time.time()+hours*3600))


def close(db,room):
    if not info(db,room):raise ValueError('Not a visitor room')
    with db:retire(db,room,time.time())
    return dict(ok=True,visitor=info(db,room))


def listing(db):
    return [dict(room=r[0],name=r[1],**info(db,r[0])) for r in db.execute(
        'SELECT v.room,r.name FROM visitor_rooms v JOIN rooms r ON r.id=v.room ORDER BY v.expires DESC')]
