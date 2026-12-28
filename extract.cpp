// Streaming extractor for a sorted Geofabrik or OSM France PBF. C++17, zlib.
#include <algorithm>
#include <cstdint>
#include <unistd.h>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <zlib.h>
using namespace std;
namespace fs=std::filesystem;
using V=string_view; using U=uint64_t; using I=uint32_t; using L=int64_t;
void check(bool x,const char*m){if(!x){fprintf(stderr,"failed %s\n",m);exit(2);}}
auto start=chrono::steady_clock::now();
void mark(const char*m){printf("%.3fs %s\n",chrono::duration<double>(chrono::steady_clock::now()-start).count(),m);fflush(stdout);}
struct Wire {
 const unsigned char *p,*e;
 Wire(V s={}):p((const unsigned char*)s.data()),e(p+s.size()){}
 bool more(){return p!=e;}
 U val(){U v=0;int i=0;while(true){check(p<e&&i<=63,"varint");auto c=*p++;v|=U(c&127)<<i;if(c<128)return v;i+=7;}}
 L sint(){U v=val();return (v>>1)^-(v&1);}
 U num=0; V bytes;
 int next(){if(!more())return 0;U k=val();check(k>=8,"field");int t=k&7;
 if(t==0)num=val();else{check(t==2||t==1||t==5,"type");U n=t==2?val():t==1?8:4;check(n<=U(e-p),"length");bytes=V((const char*)p,n);p+=n;}
 return int(k>>3);}
};
vector<V> st;
V str(U n){check(n<st.size(),"tag index");return st[n];}
bool granted(V v){return v=="yes"||v=="designated"||v=="permissive"||v=="official";}
struct Tags {
 bool deny=false,ban=false,side=false,foot=false,alley=true,forward=true,backward=true,explicitDir=false;
 V hw,oneway,dir="no";
 void add(V k,V v,bool node=false){
 if((k.size()>=12&&k.substr(k.size()-12)==":conditional")||k=="opening_hours"||((k=="foot"||k=="access")&&!granted(v)))deny=true;
 if(node){if((k=="barrier"&&v!="bollard")||(k=="locked"&&v=="yes")||(k=="highway"&&v=="construction"))deny=true;return;}
 if(k=="highway")hw=v;
 else if(k=="foot")foot=granted(v);
 else if(k=="service")alley=v=="alley";
 else if(k=="sidewalk")side=v=="both"||v=="left"||v=="right"||v=="yes";
 else if(k=="oneway")oneway=v;
 else if(k=="oneway:foot"){dir=v;explicitDir=true;}
 else if(k=="foot:forward")forward=granted(v);
 else if(k=="foot:backward")backward=granted(v);
 else if((k=="area"&&v=="yes")||k=="construction"||k=="disused"||k=="abandoned"||(k=="route"&&v=="ferry")||(k=="indoor"&&v=="yes")||(k=="sac_scale"&&v!="hiking"))deny=true;
 else if((k=="type"&&v=="restriction:foot")||k=="restriction:foot"||k.substr(0,17)=="restriction:foot:")ban=true;
 }
 I flags(){
 if(deny||hw.empty()||hw=="motorway"||hw=="motorway_link"||hw=="trunk"||hw=="trunk_link"||hw=="construction"||hw=="proposed"||hw=="busway"||hw=="raceway"||hw=="corridor")return 0;
 bool path=hw=="footway"||hw=="pedestrian"||hw=="steps"||hw=="path";
 if(path&&!explicitDir&&(oneway=="yes"||oneway=="-1"||oneway=="1"||oneway=="true"))return 0;
 if(!(path||foot||side||hw=="living_street"||hw=="residential"||hw=="unclassified"||hw=="tertiary"||(hw=="service"&&alley)))return 0;
 if(dir!="yes"&&dir!="no"&&dir!="-1")return 0;
 I f=(dir!="-1"&&forward)+2*(dir!="yes"&&backward);return f?(f+4*(hw=="steps")):0;}
};
template<class T>struct Files{
 map<int,FILE*> f; string prefix;
 Files(string s):prefix(s){}
 string name(int i){return prefix+to_string(i)+".bin";}
 void add(int i,T t){FILE*&h=f[i];if(!h){h=fopen(name(i).c_str(),"wbx");check(h,"create scratch");setvbuf(h,nullptr,_IOFBF,262144);}
 check(fwrite(&t,sizeof t,1,h)==1,"write scratch");}
 void close(){for(auto&[i,h]:f)if(h){check(!fclose(h),"close scratch");h=nullptr;}}
 vector<T> get(int i){string n=name(i);if(!fs::exists(n))return {};
 U size=fs::file_size(n);check(size%sizeof(T)==0&&size<700000000,"scratch size");vector<T> v(size/sizeof(T));FILE*h=fopen(n.c_str(),"rb");check(h&&fread(v.data(),sizeof(T),v.size(),h)==v.size()&&!fclose(h),"read scratch");fs::remove(n);return v;}
};
const int SH=27,SHIFT=21,BAND=20;
const U MASK=(1ULL<<56)-1;
struct Ref{U id;I pos,way;};
struct Pt{U id;int y,x;};
struct Item{Pt point;I pos;};
struct Edge{Pt a,b;};
Files<Ref> refs("ref");Files<Item> seq("seq");Files<Edge> bands("band");
U ways=0,roads=0,nn=0,nref=0,matched=0,blocked=0,wprev=0,edges=0;
unordered_set<U> restricted;
vector<Ref> rr;int part=-1;size_t cursor=0;U prevID=0;
void node(U id,L y,L x,bool deny){
 check(id>prevID,"unsorted nodes");prevID=id;nn++;
 int b=id>>SH;
 if(b!=part){part=b;cursor=0;rr.clear();rr.shrink_to_fit();rr=refs.get(b);sort(rr.begin(),rr.end(),[](auto&a,auto&b){return (a.id&MASK)<(b.id&MASK);});}
 while(cursor<rr.size()&&(rr[cursor].id&MASK)<id)cursor++;
 if(cursor==rr.size()||(rr[cursor].id&MASK)!=id)return;
 check(abs(y)<=90000000000LL&&abs(x)<=180000000000LL,"latlon");
 int lat=nearbyint((double(y)/1e9)*1e6),lon=nearbyint((double(x)/1e9)*1e6);
 while(cursor<rr.size()&&(rr[cursor].id&MASK)==id){
 auto r=rr[cursor++];matched++;if(deny||restricted.count(r.way)){blocked++;continue;}
 seq.add(r.pos>>SHIFT,{{r.id,lat,lon},r.pos});}
}
void entity(int kind,V data,L gran,L lat,L lon){
 Wire w(data),keys,values,ids,ys,xs,kv,types;U ident=0;L y=0,x=0;
 while(int k=w.next()){
 if(kind==2){switch(k){case 1:ids=w.bytes;break;case 8:ys=w.bytes;break;case 9:xs=w.bytes;break;case 10:kv=w.bytes;break;}}
 else switch(k){case 1:ident=w.num;break;case 2:keys=w.bytes;break;case 3:values=w.bytes;break;
 case 8:if(kind==1)y=(w.num>>1)^-(w.num&1);else ids=w.bytes;break;
 case 9:if(kind==1)x=(w.num>>1)^-(w.num&1);else ids=w.bytes;break;case 10:types=w.bytes;break;}
 }
 if(kind==2){L id=0;bool tags=kv.more();while(ids.more()){id+=ids.sint();y+=ys.sint();x+=xs.sint();Tags t;
 if(tags)while(U k=kv.val())t.add(str(k),str(kv.val()),true);
 node(id,lat+y*gran,lon+x*gran,t.deny);}check(!ys.more()&&!xs.more()&&!kv.more(),"dense arrays");return;}
 Tags t;while(keys.more())t.add(str(keys.val()),str(values.val()),kind==1);check(!values.more(),"keys");
 if(kind==1)node((ident>>1)^-(ident&1),lat+y*gran,lon+x*gran,t.deny);
 if(kind==4&&t.ban){L m=0;while(ids.more()){m+=ids.sint();if(types.val()==1)restricted.insert(m);}}
 if(kind!=3)return;
 ways++;I flags=t.flags();if(!flags)return;roads++;L id=0;bool first=true;
 while(ids.more()){id+=ids.sint();check(id>0&&U(id)<MASK&&ident<=UINT32_MAX&&nref<UINT32_MAX,"reference");
 refs.add(id>>SH,{U(id)|(U(flags+8*first)<<56),I(nref++),I(ident)});first=false;}
}
string stamp;vector<U> offsets;
void scan(const char*path,bool second){
 FILE*h=fopen(path,"rb");check(h,"input");string head,blob,raw;size_t idx=0;
 while(true){if(second){if(idx>=offsets.size())break;check(!fseeko(h,offsets[idx++],SEEK_SET),"seek");}
 U pos=ftello(h);unsigned char sz[4];size_t r=fread(sz,1,4,h);if(!r&&feof(h))break;check(r==4,"frame");
 U n=0;for(auto c:sz)n=n*256+c;check(n>0&&n<65536,"header");head.resize(n);check(fread(head.data(),1,n,h)==n,"header read");
 Wire a(head);V type;U size=0;while(int k=a.next()){if(k==1)type=a.bytes;if(k==3)size=a.num;}check(size>0&&size<=33554432,"blob");blob.resize(size);check(fread(blob.data(),1,size,h)==size,"blob read");
 Wire b(blob);V data,z;uLong len=0;
 while(int k=b.next()){if(k==1)data=b.bytes;if(k==2)len=b.num;if(k==3)z=b.bytes;}
 if(z.size()){check(len>0&&len<=33554432,"raw size");raw.resize(len);uLong actual=len;check(uncompress((Bytef*)raw.data(),&actual,(const Bytef*)z.data(),z.size())==Z_OK&&actual==len,"zlib");data=raw;}check(data.size(),"codec");
 Wire blk(data);
 if(type=="OSMHeader"){while(int k=blk.next())if(k==32){time_t ts=blk.num;char date[40];strftime(date,40,"%Y-%m-%dT%H:%M:%SZ",gmtime(&ts));printf("OSM %s\n",date);stamp=string(date,10);}continue;}
 check(type=="OSMData","content");
 vector<V> groups;V strings;L gran=100,lat=0,lon=0;
 while(int k=blk.next()){if(k==1)strings=blk.bytes;if(k==2)groups.push_back(blk.bytes);if(k==17)gran=blk.num;if(k==19)lat=blk.num;if(k==20)lon=blk.num;}
 bool nodes=false,ready=false;
 for(V group:groups){Wire g(group);while(int kind=g.next()){bool isNode=kind==1||kind==2;nodes|=isNode;if(second!=isNode)continue;
 if(!ready){Wire s(strings);st.clear();while(int k=s.next())if(k==1)st.push_back(s.bytes);ready=true;}
 entity(kind,g.bytes,gran,lat,lon);}}
 if(nodes&&!second)offsets.push_back(pos);
 if(!second&&pos/400000000!=(pos+4+n+size)/400000000)mark(("scanned "+to_string(pos+4+n+size)).c_str());
 if(second&&idx%1000==0)mark(("node blocks "+to_string(idx)+" / "+to_string(offsets.size())).c_str());
 }
 check(!ferror(h),"input io");fclose(h);
}
void assemble(){
 Pt last={};
 for(I i=0;U(i)<<SHIFT<nref;i++){
 auto list=seq.get(i);vector<Pt> v(1<<SHIFT);for(auto&p:list)v[p.pos%v.size()]=p.point;
 for(auto p:v){
 if(last.id&&p.id&&!(p.id>>59)&&(p.x!=last.x||p.y!=last.y)){
 edges++;auto base=[](int v){return v/500000-(v%500000<0);};
 for(int a=base(p.y-55000);a<=base(p.y+55000);a++)
 for(int b=base(p.x-90000);b<=base(p.x+90000);b++)
 bands.add((a+180)*1000+b+360,{last,p});}
 last=p;}}
 bands.close();
}

// Partition the graph into padded geographic cells. Keep actual OSM node IDs
// until each tile is indexed, so overpasses do not become intersections.
#include <sstream>
#include <fstream>
#include <iomanip>
constexpr int S=500000, Y=55000, X=90000;
int divDown(int a,int b){return a/b-(a%b<0);}
void render(const vector<Edge>& es,int y,int x,int width,string id){
 vector<Pt> pts;vector<pair<U,U>> pairs;
 int b=y-Y,l=x-X,t=y+width+Y,r=x+width+X;
 auto contains=[&](Pt p){return p.y>=b&&p.y<=t&&p.x>=l&&p.x<=r;};
 bool inner=false;
 for(auto e:es){
  auto a=e.a,c=e.b;
  if(!contains(a)||!contains(c))continue;
  inner |= c.y>=y&&c.y<y+width&&c.x>=x&&c.x<x+width;
  inner |= a.y>=y&&a.y<y+width&&a.x>=x&&a.x<x+width;
  int flags=c.id>>56;a.id&=MASK;c.id&=MASK;
  if(a.id==c.id)continue;
  pts.push_back(a);pts.push_back(c);
  if(flags&1)pairs.emplace_back(a.id,(c.id<<1)|!!(flags&4));
  if(flags&2)pairs.emplace_back(c.id,(a.id<<1)|!!(flags&4));
 }
 if(!inner||pairs.empty())return;
 if((pts.size()*5+pairs.size()*4)>14000000 && width>62500){
  vector<Pt>().swap(pts);vector<pair<U,U>>().swap(pairs);
  for(int i=0;i<4;i++)render(es,y+(i/2)*width/2,x+(i%2)*width/2,width/2,id+char('0'+i));
  return;
 }
 auto tile=[](Pt p){return make_pair(divDown(p.y,10000),divDown(p.x,10000));};
 sort(pts.begin(),pts.end(),[&](Pt a,Pt b){return make_pair(tile(a),a.id)<make_pair(tile(b),b.id);});
 pts.erase(unique(pts.begin(),pts.end(),[](Pt a,Pt b){return a.id==b.id;}),pts.end());
 unordered_map<U,I> ids;for(I i=0;i<pts.size();i++)ids[pts[i].id]=i;
 vector<vector<I>> arcs(pts.size());
 for(auto [a,c]:pairs)arcs[ids.at(a)].push_back(ids.at(c>>1)|((c&1)<<31));
 string data;ostringstream h;
 h<<setprecision(11)<<"{\"version\":2,\"city\":\""<<id<<"\",\"snapshot\":\""<<stamp<<"\",\"source\":\"OpenStreetMap contributors, ODbL 1.0\",\"bounds\":{\"south\":"<<b/1e6<<",\"west\":"<<l/1e6<<",\"north\":"<<t/1e6<<",\"east\":"<<r/1e6<<"},\"tiles\":[";
 for(I i=0;i<pts.size();){
  auto k=tile(pts[i]);I j=i;while(j<pts.size()&&tile(pts[j])==k)j++;
  if(i)h<<',';
  h<<'['<<k.first<<','<<k.second<<','<<i<<','<<(j-i)<<','<<data.size()<<']';
  for(;i<j;i++){
   auto p=pts[i];uint16_t a=p.y-k.first*10000,c=p.x-k.second*10000;
   auto& targets=arcs[i];sort(targets.begin(),targets.end());
   targets.erase(unique(targets.begin(),targets.end()),targets.end());
   check(targets.size()<=255,"degree");
   data.append((char*)&a,2);data.append((char*)&c,2);data.push_back(char(targets.size()));
   for(auto v:targets)data.append((char*)&v,4);
  }
 }
 h<<"]}";string header=h.str();I len=header.size();check(len<=1048576&&data.size()+len<24000000,"asset size");
 ofstream f("../out/"+id+".roads",ios::binary);f.write((char*)&len,4);f<<header<<data;f.close();check(bool(f),"asset");
}
int main(int argc,char**argv){
 check(argc==5&&!chdir(argv[2]),"input workdir prefix date");
 scan(argv[1],false);refs.close();if(stamp.empty())stamp=argv[4];check(stamp.size()==10&&ways,"metadata");
 scan(argv[1],true);seq.close();vector<Ref>().swap(rr);check(!nref||matched>=nref*0.995,"missing nodes");
 assemble();printf("%s %s edges=%llu\n",argv[3],stamp.c_str(),(unsigned long long)edges);
 for(auto& [key,_]:bands.f){
  auto es=bands.get(key);int y=key/1000-180,x=key%1000-360;
  render(es,y*S,x*S,S,string(argv[3])+"_"+to_string(y+180)+"_"+to_string(x+360)+"_");
 }
}
