// No third-party dependencies. The signing step has only contents: read.
import {createPrivateKey,createPublicKey,sign} from 'node:crypto';
import {appendFileSync,writeFileSync,readFileSync} from 'node:fs';
const {REGION:r,TAG:tag,GITHUB_REPOSITORY:repo,GITHUB_SHA:sha}=process.env;
if(repo!=='saku-apps/runartwalk-international-roads'||!['tw','kr','fr','dom'].includes(r))throw Error('unexpected scope');
const info=JSON.parse(readFileSync('meta.json'));
if(info.tag_name!==tag||info.target_commitish!==sha||info.draft||info.author.login!=='github-actions[bot]')throw Error('invalid release');
const list=JSON.parse(readFileSync('files.json')).flat();
const assets={};
let total=0;
for(const a of list){
 const m=/^([a-z]+)_([0-9]{1,3})_([0-9]{1,3})_([0-3]{0,3})-([0-9]{4}-[0-9]{2}-[0-9]{2})\.roads$/.exec(a.name);
 if(!m||!/^sha256:[a-f0-9]{64}$/.test(a.digest)||a.state!=='uploaded'||a.size<=36||a.size>24000032||a.uploader.login!=='github-actions[bot]')throw Error('asset shape');
 if(r==='dom'?!['guyane','reunion','guadeloupe','mayotte','martinique','saintmartin','saintbarthelemy','newcaledonia','wallisetfutuna','polynesie','francetaaf','clipperton','spm'].includes(m[1]):m[1]!==r)throw Error('source');
 const id=a.name.slice(0,-17);
 if(assets[id])throw Error('duplicate');
 assets[id]={date:m[5],bytes:a.size,digest:a.digest.slice(7)};
 total+=a.size;
}
if(list.length<({fr:320,kr:30,tw:10,dom:15})[r]||list.length>990)throw Error('count');
if(r==='dom'&&new Set(list.map(a=>a.name.split('_')[0])).size<11)throw Error('incomplete');
const seq=Number(process.env.GITHUB_RUN_ID)*100+Number(process.env.GITHUB_RUN_ATTEMPT);
const body=Buffer.from(JSON.stringify({version:1,region:r,sequence:seq,tag,issued:Math.floor(Date.now()/1000),assets}));
const key=createPrivateKey({key:Buffer.from(process.env.OVERSEAS_ROAD_KEY,'base64'),type:'pkcs8',format:'der'});
const pub=createPublicKey(key).export({format:'jwk'}).x;
console.log('PUBLIC',pub,r,list.length,total);
const doc=JSON.stringify({body:body.toString('base64'),signature:sign(null,body,key).toString('base64')});
if(doc.length>280000)throw Error('manifest too large');
appendFileSync(process.env.GITHUB_OUTPUT,'feed='+Buffer.from(doc).toString('base64')+'\n');

