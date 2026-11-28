/* Inputs are public clue results. NaN denotes an unavailable probability. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define N 1200
#define V (N+40)
#define E (V*12+32)
#define COVERED (-101)
static int pc(int x){int n=0;for(;x;x&=x-1)n++;return n;}
static int info(int j,int w,int h,const int16_t *b,const double *p){int n=0;for(int y=j/w-1;y<=j/w+1;y++)for(int x=j%w-1;x<=j%w+1;x++){if(x<0||x>=w||y<0||y>=h||y*w+x==j)continue;int k=y*w+x;if(b[k]==COVERED&&(!isfinite(p[k])||(p[k]>0&&p[k]<1)))n++;}return n;}
int cw_policy_select(int w,int h,const int16_t *b,const uint8_t *flags,const double *p,const uint8_t *exact,int opening,int exact_only,int32_t *out){
 int n=w*h,k=0,best=-1; if(n<1||n>N)return 0;
 if(opening){int bestflag=2,bestnb=-1,bestdist=99999;for(int i=0;i<n;i++)if(b[i]==COVERED&&flags[i]<=4){int f=flags[i]!=0,nb=(1+(i%w>0)+(i%w+1<w))*(1+(i/w>0)+(i/w+1<h))-1,dist=abs(2*(i%w)-(w-1))+abs(2*(i/w)-(h-1));if(f<bestflag||(f==bestflag&&(nb>bestnb||(nb==bestnb&&dist<bestdist)))){best=i;bestflag=f;bestnb=nb;bestdist=dist;}}if(best>=0)out[k++]=best;return k;}
 for(int i=0;i<n;i++)if(b[i]==COVERED&&flags[i]<=4&&p[i]==0&&exact[i])out[k++]=i;if(k)return k;
 double lo=2;for(int i=0;i<n;i++)if(b[i]==COVERED&&flags[i]<=4&&isfinite(p[i])&&p[i]>=0&&p[i]<1&&(p[i]>0||exact[i])&&(!exact_only||exact[i]))if(p[i]<lo)lo=p[i];
 int bestinfo=-1;double br=2;for(int i=0;i<n;i++){if(b[i]!=COVERED||flags[i]>4||!isfinite(p[i])||p[i]<0||p[i]>=1||(!exact[i]&&p[i]==0)||(exact_only&&!exact[i]))continue;if(p[i]>lo+(exact[i]?1e-12:fmin(.002,lo*.1)))continue;int q=info(i,w,h,b,p);if(q>bestinfo||(q==bestinfo&&p[i]<br)){best=i;bestinfo=q;br=p[i];}}if(best>=0)out[k++]=best;return k;
}
typedef struct {int to,next,cap,cost;} Edge;
typedef struct {int id,q,mask,cost[5],ref[5];} Item;
static void edge(Edge *es,int *head,int *tail,int *ne,int a,int b,int cap,int cost){int k=*ne;es[k]=(Edge){b,-1,cap,cost};es[k+1]=(Edge){a,-1,0,-cost};if(head[a]<0)head[a]=k;else es[tail[a]].next=k;tail[a]=k;if(head[b]<0)head[b]=k+1;else es[tail[b]].next=k+1;tail[b]=k+1;*ne+=2;}
static int flow(Item *it,int ni,const int *caps,uint8_t *targets){
 Edge *es=malloc(sizeof(Edge)*E);if(!es)return 0;int head[V],tail[V],pot[V]={0},ne=0,typ=ni+1,sink=typ+5,nv=sink+1,demand=0,sent=0;for(int i=0;i<nv;i++)head[i]=tail[i]=-1;
 for(int i=0;i<ni;i++){Item *q=&it[i];edge(es,head,tail,&ne,0,i+1,q->q,0);demand+=q->q;for(int t=0;t<5;t++){q->ref[t]=-1;if(q->mask&(1<<t)){q->ref[t]=ne;edge(es,head,tail,&ne,i+1,typ+t,q->q,q->cost[t]);}}}
 for(int t=0;t<5;t++)edge(es,head,tail,&ne,typ+t,sink,caps[t],0);
 while(sent<demand){int dist[V],prev[V];uint8_t used[V]={0};for(int i=0;i<nv;i++){dist[i]=1000000000;prev[i]=-1;}dist[0]=0;
  for(;;){int u=-1;for(int i=0;i<nv;i++)if(!used[i]&&dist[i]<1000000000&&(u<0||dist[i]<dist[u]))u=i;if(u<0)break;used[u]=1;for(int e=head[u];e>=0;e=es[e].next){Edge a=es[e];if(a.cap<=0)continue;int z=dist[u]+a.cost+pot[u]-pot[a.to];if(z<dist[a.to]){dist[a.to]=z;prev[a.to]=e;}}}
  if(prev[sink]<0){free(es);return 0;}for(int i=0;i<nv;i++)if(dist[i]<1000000000)pot[i]+=dist[i];int f=demand-sent;for(int v=sink;v;v=es[prev[v]^1].to)if(es[prev[v]].cap<f)f=es[prev[v]].cap;for(int v=sink;v;v=es[prev[v]^1].to){es[prev[v]].cap-=f;es[prev[v]^1].cap+=f;}sent+=f;
 }
 for(int i=0;i<ni;i++)if(it[i].id>=0)for(int t=0;t<5;t++)if(it[i].ref[t]>=0&&es[it[i].ref[t]].cap<it[i].q){targets[it[i].id]=t;break;}free(es);return 1;
}
static int rnd(double x){double a=floor(x),f=x-a;return (int)a+(f>.5||(f==.5&&((int)a&1)));}
int cw_policy_flags(int n,const int16_t *b,const uint8_t *flags,const double *p,const uint8_t *exact,const uint8_t *masks,const double *scores,const uint8_t *available,int scores_exact,const int32_t *counts,int allow_guess,int32_t *indices,uint8_t *targets_out){
 if(n<1||n>N)return 0;int nh=0,cap[5],rem[5],fact[N],nf=0,mask[N],total=0;uint8_t targets[N]={0};int reliable=counts!=NULL;
 for(int i=0;i<n;i++)if(b[i]==COVERED){nh++;if(p[i]==1&&exact[i]&&flags[i]<=4){int m=masks[i]&30;if(!m)return -1;fact[nf++]=i;mask[i]=m;}}
 if(!nf)return 0;if(reliable){for(int t=1;t<5;t++){cap[t]=counts[t-1];if(cap[t]<0)reliable=0;total+=cap[t];}cap[0]=nh-total;if(cap[0]<0)reliable=0;}for(int t=0;t<5;t++)rem[t]=reliable?cap[t]:nh;
 for(int k=0;k<nf;k++){int i=fact[k],m=mask[i];if(pc(m)==1)for(int t=1;t<5;t++)if(m==(1<<t)&&rem[t]>0)rem[t]--;}
 Item *items=calloc((size_t)(nf+32),sizeof(Item));if(!items)return -1;int ni=0;uint8_t isfact[N]={0};
 for(int k=0;k<nf;k++){int i=fact[k],m=mask[i];isfact[i]=1;Item q={.id=i,.q=1,.mask=m};if(pc(m)==1){for(int t=1;t<5;t++)if(m==(1<<t))targets[i]=t;items[ni++]=q;continue;}if(!allow_guess){targets[i]=(m&(1<<flags[i]))?flags[i]:0;continue;}
  double a[5]={0},z=0;int ok=available&&available[i];for(int t=1;t<5;t++)if(m&(1<<t)){a[t]=scores[i*5+t];if(!isfinite(a[t])||a[t]<0)ok=0;z+=a[t];}if(!ok||!(z>0)){z=0;for(int t=1;t<5;t++)if(m&(1<<t)){a[t]=fmax(1e-6,rem[t]);z+=a[t];}}
  int best=2147483647;for(int t=1;t<5;t++)if(m&(1<<t)){q.cost[t]=rnd(100000*(1-a[t]/z+(flags[i]==t?0:scores_exact?.000001:.02)));if(q.cost[t]<best){best=q.cost[t];targets[i]=t;}}items[ni++]=q;
 }
 if(allow_guess&&reliable){int groups[32]={0},order[32],ng=0;for(int i=0;i<n;i++)if(b[i]==COVERED&&!isfact[i]){int m=masks[i]?masks[i]:31;if(exact[i]){if(p[i]==0)m&=1;else if(p[i]==1)m&=30;}if(!groups[m])order[ng++]=m;groups[m]++;}for(int k=0;k<ng;k++){int m=order[k];items[ni++]=(Item){.id=-1,.q=groups[m],.mask=m};}if(!flow(items,ni,cap,targets)){for(int k=0;k<nf;k++){int i=fact[k],m=mask[i];if(pc(m)!=1)targets[i]=(m&(1<<flags[i]))?flags[i]:0;}}}
 free(items);int k=0;for(int unique=1;unique>=0;unique--)for(int clear=0;clear<=1;clear++)for(int j=0;j<nf;j++){int i=fact[j];if((pc(mask[i])==1)!=unique||(targets[i]==0)!=clear||targets[i]==flags[i])continue;indices[k]=i;targets_out[k++]=targets[i];}return k;
}
