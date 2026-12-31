import {test} from 'node:test';
import assert from 'node:assert/strict';
import {PGlite} from '@electric-sql/pglite';
import {Pool} from 'pg';
import {readFile} from 'node:fs/promises';
import crypto,{randomUUID} from 'node:crypto';
import {syncBuiltinESMExports} from 'node:module';
import {makeApp} from './app.js';
import {passwordHash} from './security.js';

test('a failed login costs one scrypt whether or not the account exists',async(t)=>{
 const account={id:randomUUID(),password:passwordHash('test-password-123')};
 const pool={query:async(_sql:string,[email]:string[])=>email==='known@test.dev'?{rows:[account],rowCount:1}:{rows:[],rowCount:0}};
 const app=await makeApp(pool as unknown as Pool);t.after(()=>app.close());
 const scrypt=t.mock.method(crypto,'scryptSync');syncBuiltinESMExports();
 t.after(()=>{scrypt.mock.restore();syncBuiltinESMExports();});
 for(const url of ['/api/login','/api/device/login']) for(const email of ['known@test.dev','missing@test.dev']) {
  scrypt.mock.resetCalls();
  const answer=await app.inject({method:'POST',url,payload:{email,password:'wrong',name:'Test DME'}});
  assert.equal(answer.statusCode,401);
  assert.equal(scrypt.mock.callCount(),1,`${url} for ${email}`);
 }
});

test('account login, scoped access, deduplication, offline replay and immutable reports',async(t)=>{
 const db=new PGlite();await db.exec(await readFile('server/schema.sql','utf8'));
 const adapter={query:async(sql:string,params?:any[])=>{const r=await db.query(sql,params);return {rows:r.rows,rowCount:r.rows.length||r.affectedRows||0};},connect:async()=>({...adapter,release(){}})};
 const pool=adapter as unknown as Pool, app=await makeApp(pool);
 t.after(async()=>{await app.close();await db.close();});
 const admin=randomUUID(),mapper=randomUUID(),other=randomUUID();
 for(const [id,email,role] of [[admin,'admin@test.dev','admin'],[mapper,'mapper@test.dev','mapper'],[other,'other@test.dev','mapper']]) await pool.query('INSERT INTO users VALUES($1,$2,$3,$4,$5,true)',[id,email,email,passwordHash('test-password-123'),role]);
 async function login(email:string){const r=await app.inject({method:'POST',url:'/api/login',payload:{email,password:'test-password-123'}});assert.equal(r.statusCode,200,r.body);return {cookie:r.headers['set-cookie']!.toString().split(';')[0]};}
 const a=await login('admin@test.dev'),m=await login('mapper@test.dev'),o=await login('other@test.dev');
 const project=(await app.inject({method:'POST',url:'/api/projects',headers:a,payload:{name:'Pilot'}})).json().id;
 const map=(await app.inject({method:'POST',url:'/api/maps',headers:a,payload:{projectId:project,name:'Map',filename:'map.otbm'}})).json().id;
 assert.equal((await app.inject({method:'PUT',url:'/api/members',headers:a,payload:{projectId:project,userId:mapper,enabled:true}})).statusCode,200);
 assert.equal((await app.inject({method:'POST',url:'/api/projects',headers:m,payload:{name:'Denied'}})).statusCode,403);
 assert.equal((await app.inject({method:'PATCH',url:'/api/maps/'+map,headers:m,payload:{filename:'map.otbm',tracked:false}})).statusCode,403);
 assert.equal((await app.inject({method:'PATCH',url:'/api/maps/'+map,headers:a,payload:{filename:'C:/maps/map.otbm',tracked:true}})).statusCode,400);
 assert.equal((await app.inject({method:'POST',url:'/api/device/login',payload:{email:'mapper@test.dev',password:'wrong',name:'Test DME'}})).statusCode,401);
 const paired=await app.inject({method:'POST',url:'/api/device/login',payload:{email:'mapper@test.dev',password:'test-password-123',name:'Test DME'}});assert.equal(paired.statusCode,200,paired.body);const device=paired.json(),headers={authorization:'Bearer '+device.token};
 const rules=(await app.inject({url:'/api/device/maps',headers})).json();assert.equal(rules[0].filename,'map.otbm');assert.equal(rules[0].tracked,true);
 assert.equal((await app.inject({method:'PATCH',url:'/api/maps/'+map,headers:a,payload:{filename:'map.otbm',tracked:false}})).statusCode,200);
 assert.equal((await app.inject({url:'/api/device/maps',headers})).json()[0].tracked,false);
 await app.inject({method:'PATCH',url:'/api/maps/'+map,headers:a,payload:{filename:'map.otbm',tracked:true}});
 assert.equal(paired.json().accountName,'mapper@test.dev');
 const session=randomUUID(),at=new Date(Date.now()-60000).toISOString();
 const event={id:randomUUID(),sessionId:session,mapId:map,seq:1,at,kind:'edit',tiles:100};
 for(let i=0;i<2;i++) assert.equal((await app.inject({method:'POST',url:'/api/device/events',headers,payload:{events:[event]}})).statusCode,200);
 assert.equal((await pool.query('SELECT count(*) AS count FROM events')).rows[0].count,1);
 const now=new Date(),day=now.toISOString().slice(0,10),url='/api/report?from='+day+'&to='+day+'&zone=UTC';
 const report=await app.inject({url,headers:m});assert.equal(report.statusCode,200,report.body);assert.equal(report.json().totals.edits,1);assert.equal(report.json().totals.tiles,100);
 const personal=await app.inject({url:'/api/device/summary',headers});assert.equal(personal.statusCode,200,personal.body);assert.equal(personal.json().totals.tiles,100);
 assert.equal((await app.inject({url:'/api/device/summary?userId='+other,headers})).statusCode,400);
 assert.equal((await app.inject({url:'/api/device/summary'})).statusCode,401);
 const otherDevice=(await app.inject({method:'POST',url:'/api/device/login',payload:{email:'other@test.dev',password:'test-password-123',name:'Other'}})).json();
 assert.equal((await app.inject({url:'/api/device/summary',headers:{authorization:'Bearer '+otherDevice.token}})).json().totals.tiles,0);
 const adminDevice=(await app.inject({method:'POST',url:'/api/device/login',payload:{email:'admin@test.dev',password:'test-password-123',name:'Admin DME'}})).json();
 assert.equal((await app.inject({url:'/api/device/summary',headers:{authorization:'Bearer '+adminDevice.token}})).json().totals.tiles,0);
 assert.equal(report.json().mappers.length,1);assert.equal(report.json().mappers[0].id,mapper);assert.equal(report.json().mappers[0].tiles,100);assert.equal(report.json().mappers[0].sessions,1);
 assert.equal((await app.inject({url,headers:o})).json().mappers.length,0);
 assert.equal((await app.inject({url,headers:o})).json().sessions.length,0);
 assert.equal((await app.inject({url:url+'&userId='+mapper,headers:o})).statusCode,403);
 assert.equal((await app.inject({url:'/api/sessions/'+session,headers:o})).statusCode,403);
 assert.equal((await app.inject({method:'PATCH',url:'/api/sessions/'+session+'/note',headers:m,payload:{note:'Reviewed',edits:999}})).statusCode,200);
 assert.equal((await app.inject({url:'/api/sessions/'+session,headers:m})).json().edits,1);
 const replay={...event,id:randomUUID(),seq:2,at:new Date(Date.now()-3600000).toISOString(),kind:'heartbeat',status:'active'};
 assert.equal((await app.inject({method:'POST',url:'/api/device/events',headers,payload:{events:[replay]}})).statusCode,200);
 assert.equal((await app.inject({url,headers:m})).json().live[0].status,'offline');
 const illegal={...event,id:randomUUID(),seq:3,mapId:randomUUID()};assert.equal((await app.inject({method:'POST',url:'/api/device/events',headers,payload:{events:[illegal]}})).statusCode,403);
 assert.equal((await app.inject({method:'POST',url:'/api/devices/'+device.deviceId+'/revoke',headers:m,payload:{}})).statusCode,200);
 assert.equal((await app.inject({url:'/api/device/maps',headers})).statusCode,401);
 const again=(await app.inject({method:'POST',url:'/api/device/login',payload:{email:'mapper@test.dev',password:'test-password-123',name:'Second login'}})).json();
 const nextHeaders={authorization:'Bearer '+again.token};
 const logout={id:randomUUID(),sessionId:null,mapId:null,seq:1,at:new Date().toISOString(),kind:'logout'};
 assert.equal((await app.inject({method:'POST',url:'/api/device/events',headers:nextHeaders,payload:{events:[logout]}})).statusCode,200);
 assert.equal((await app.inject({url:'/api/device/maps',headers:nextHeaders})).statusCode,401);
 await pool.query('UPDATE users SET enabled=false WHERE id=$1',[mapper]);
 assert.equal((await app.inject({method:'POST',url:'/api/device/login',payload:{email:'mapper@test.dev',password:'test-password-123',name:'Disabled'}})).statusCode,401);

});
