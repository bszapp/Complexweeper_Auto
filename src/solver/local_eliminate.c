/* Bounded variable elimination, native counterpart of verifyLocalRisk/typeRefine.
 * A completed factor product may eliminate impossible values. Approximate
 * positive unary weights are never interpreted as exact global probabilities. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#define N 1200
#define V 23
#define F 64
#define LIM 110000
#define COVERED (-101)
#define MIN(a,b) ((a)<(b)?(a):(b))
static const int dx[5]={0,1,-1,0,0},dy[5]={0,0,0,1,-1};
static int pc(int x){int n=0;for(;x;x&=x-1)n++;return n;}
static int one(int x){for(int i=0;i<5;i++)if(x==(1<<i))return i;return -1;}
static int allowed(int mode,int clue,int x,int y,int used){return clue==-100?!used:used&&x*x+(mode?-1:1)*y*y==clue;}
#ifdef _WIN32
__declspec(dllimport) int __stdcall QueryPerformanceFrequency(int64_t*);
__declspec(dllimport) int __stdcall QueryPerformanceCounter(int64_t*);
static double nowms(void){static int64_t f=0;int64_t v;if(!f)QueryPerformanceFrequency(&f);QueryPerformanceCounter(&v);return 1000.0*(double)v/(double)f;}
#else
static double nowms(void){return 1000.0*(double)clock()/CLOCKS_PER_SEC;}
#endif
typedef struct{int n,v[8],clue,id,raw;} Clue;
typedef struct{int n,c[8];} Adj;
typedef struct{int n,v[V],stride[V],len;double *a;} Fac;
typedef struct{int w,h,n,mode,nc;Clue c[N];Adj adj[N];uint8_t *d;const int16_t *b;} Board;
static int rawcount[2][9][129];static int initialized=0;
static void init(void){if(initialized)return;int a[17][17][2]={0},b[17][17][2];a[8][8][0]=1;for(int n=0;n<=8;n++){for(int x=-n;x<=n;x++)for(int y=-n;y<=n;y++)for(int u=0;u<2;u++)if(a[x+8][y+8][u]&&u){rawcount[0][n][x*x+y*y+64]+=a[x+8][y+8][u];rawcount[1][n][x*x-y*y+64]+=a[x+8][y+8][u];}if(n==8)break;memset(b,0,sizeof(b));for(int x=-n;x<=n;x++)for(int y=-n;y<=n;y++)for(int u=0;u<2;u++)if(a[x+8][y+8][u])for(int t=0;t<5;t++)b[x+8+dx[t]][y+8+dy[t]][u||(t!=0)]+=a[x+8][y+8][u];memcpy(a,b,sizeof(a));}initialized=1;}
static Board *makeboard(int w,int h,int mode,const int16_t *b,uint8_t *d){if(w<1||h<1||w*h>N)return NULL;init();Board *a=calloc(1,sizeof(*a));if(!a)return NULL;a->w=w;a->h=h;a->n=w*h;a->mode=mode;a->b=b;a->d=d;for(int i=0;i<a->n;i++){if(b[i]<-64||b[i]>64)continue;Clue c={.clue=b[i],.id=i};for(int y=i/w-1;y<=i/w+1;y++)for(int x=i%w-1;x<=i%w+1;x++){if(x<0||x>=w||y<0||y>=h||y*w+x==i)continue;int j=y*w+x;if(b[j]==COVERED&&d[j]>1)c.v[c.n++]=j;}if(!c.n)continue;c.raw=rawcount[mode][c.n][c.clue+64];int q=a->nc++;a->c[q]=c;for(int k=0;k<c.n;k++){Adj *v=&a->adj[c.v[k]];v->c[v->n++]=q;}}return a;}
static int pos(const int *a,int n,int v){for(int i=0;i<n;i++)if(a[i]==v)return i;return -1;}
static int makefac(Fac *f,const int *vs,int n,const int *sizes){memset(f,0,sizeof(*f));f->n=n;f->len=1;for(int i=0;i<n;i++){f->v[i]=vs[i];f->stride[i]=f->len;if(f->len>LIM/sizes[vs[i]])return 0;f->len*=sizes[vs[i]];}f->a=calloc((size_t)f->len,sizeof(double));return f->a!=NULL;}
static int union_scope(Fac *fs,int nf,int v,int *near,int *nn,int *scope,int *ns,const int *sizes){*nn=*ns=0;int cost=1;for(int i=0;i<nf;i++)if(pos(fs[i].v,fs[i].n,v)>=0){near[(*nn)++]=i;for(int k=0;k<fs[i].n;k++){int x=fs[i].v[k];if(pos(scope,*ns,x)<0){scope[(*ns)++]=x;if(cost>LIM/sizes[x])cost=LIM+1;else cost*=sizes[x];}}}return cost;}
static int cluster(Board *a,int root,int *vars,int *nv,int *cs,int *nc){*nv=1;vars[0]=root;*nc=0;Adj ad=a->adj[root];for(int i=0;i<ad.n;i++){int k=ad.c[i];cs[(*nc)++]=k;Clue *c=&a->c[k];for(int j=0;j<c->n;j++)if(pos(vars,*nv,c->v[j])<0){if(*nv==V)return 0;vars[(*nv)++]=c->v[j];}}if(!*nc)return 0;
 int pending[N],np=0;for(int i=0;i<*nv;i++){Adj q=a->adj[vars[i]];for(int j=0;j<q.n;j++)if(pos(pending,np,q.c[j])<0)pending[np++]=q.c[j];}
 while(*nc<15){int best=-1,bestadd=V+1,raw=0;for(int k=0;k<np;k++){int i=pending[k];if(pos(cs,*nc,i)>=0)continue;Clue *c=&a->c[i];int add=0;for(int j=0;j<c->n;j++)add+=pos(vars,*nv,c->v[j])<0;if(*nv+add>V)continue;if(add<bestadd||(add==bestadd&&c->raw<raw)){best=i;bestadd=add;raw=c->raw;}}if(best<0)break;cs[(*nc)++]=best;Clue *c=&a->c[best];for(int j=0;j<c->n;j++){int v=c->v[j];if(pos(vars,*nv,v)<0)vars[(*nv)++]=v;Adj q=a->adj[v];for(int k=0;k<q.n;k++)if(pos(pending,np,q.c[k])<0)pending[np++]=q.c[k];}}
 return 1;}
/* Fill a dense clue factor with the same low-digit-first tuple order.
 * The previous expression decoded each digit using two integer divisions.
 * Maintain the three integer invariants instead; check deadlines at the
 * same indices as the reference caller. Return -1 for a cutoff. */
static int fill_clue_factor(double *out,int len,const int *vs,int nv,const int *sizes,const int vals[][5],int mode,int clue,double deadline,int timed){
    int digits[8]={0},x=0,y=0,u=0,any=0;
    for(int k=0;k<nv;k++){int t=vals[vs[k]][0];x+=dx[t];y+=dy[t];u+=t!=0;}
    for(int i=0;i<len;i++){
        if(timed&&!(i&4095)&&nowms()>deadline)return -1;
        int ok=allowed(mode,clue,x,y,u!=0);out[i]=ok;any|=ok;
        for(int k=0;k<nv;k++){
            int v=vs[k],old=vals[v][digits[k]],carry=++digits[k]==sizes[v];
            if(carry)digits[k]=0;
            int t=vals[v][digits[k]];x+=dx[t]-dx[old];y+=dy[t]-dy[old];u+=(t!=0)-(old!=0);
            if(!carry)break;
        }
    }
    return any;
}
static int eliminate(Board *a,int root,const int *vars,int nv,const int *cs,int nc,const double *weights,double end,double *scores,uint8_t *mask){
 int sizes[V]={0},vals[V][5],active[V],rootv=pos(vars,nv,root);Fac fs[F]={0};int nf=0,ret=0;long work=0;for(int j=0;j<nv;j++){active[j]=j!=rootv;for(int t=0;t<5;t++)if(a->d[vars[j]]&(1<<t))vals[j][sizes[j]++]=t;if(!sizes[j])return -1;}
 for(int j=0;j<nc;j++){Clue *c=&a->c[cs[j]];int vv[8];for(int k=0;k<c->n;k++)vv[k]=pos(vars,nv,c->v[k]);Fac *f=&fs[nf++];if(!makefac(f,vv,c->n,sizes))goto done;int any=fill_clue_factor(f->a,f->len,f->v,f->n,sizes,vals,a->mode,c->clue,end,0);if(!any){ret=-1;goto done;}if(nowms()>end)goto done;}
 for(int j=0;j<nv;j++){Fac *f=&fs[nf++];if(!makefac(f,&j,1,sizes))goto done;for(int k=0;k<sizes[j];k++)f->a[k]=fmax(1e-4,weights[vals[j][k]]);}
 for(int step=1;step<nv;step++){if(nowms()>end)goto done;int best=-1,bc=LIM+1,near[F],scope[V],nn=0,ns=0;for(int j=0;j<nv;j++)if(active[j]){int nn0,ns0,ne[F],sc[V];int cost=union_scope(fs,nf,j,ne,&nn0,sc,&ns0,sizes);if(cost<bc){bc=cost;best=j;nn=nn0;ns=ns0;memcpy(near,ne,nn*sizeof(int));memcpy(scope,sc,ns*sizeof(int));}}if(best<0)goto done;active[best]=0;int all[V],na=0;for(int i=0;i<ns;i++)if(scope[i]!=best)all[na++]=scope[i];all[na]=best;Fac out={0};if(!makefac(&out,all,na,sizes))goto done;na++;
  int inc[V][F]={0},ix[F]={0},digits[V]={0};for(int k=0;k<nn;k++){Fac *f=&fs[near[k]];for(int j=0;j<f->n;j++)inc[pos(all,na,f->v[j])][k]=f->stride[j];}
  int complete=1,oi=0;const double *values[F];for(int k=0;k<nn;k++)values[k]=fs[near[k]].a;
  for(int i=0;i<bc;i++){if((++work&4095)==0&&(nowms()>end)){complete=0;break;}double z=1;for(int k=0;k<nn;k++){z*=values[k][ix[k]];if(!z)break;}out.a[oi]+=z;if(++oi==out.len)oi=0;
   for(int j=0;j<na;j++){int dim=sizes[all[j]];if(++digits[j]<dim){for(int k=0;k<nn;k++)ix[k]+=inc[j][k];break;}digits[j]=0;for(int k=0;k<nn;k++)ix[k]-=inc[j][k]*(dim-1);}}
  if(!complete){free(out.a);goto done;}double mx=0;for(int i=0;i<out.len;i++)mx=fmax(mx,out.a[i]);if(!mx){free(out.a);ret=-1;goto done;}for(int i=0;i<out.len;i++)out.a[i]/=mx;
  int k=0;for(int j=0;j<nf;j++){if(pos(near,nn,j)>=0)free(fs[j].a);else fs[k++]=fs[j];}nf=k;fs[nf++]=out;
 }
 {double z=0;*mask=0;for(int t=0;t<5;t++)scores[t]=0;for(int k=0;k<sizes[rootv];k++){double v=1;for(int j=0;j<nf;j++)v*=fs[j].a[fs[j].n?k:0];int t=vals[rootv][k];scores[t]=v;z+=v;if(v>0)*mask|=1<<t;}if(!z){ret=-1;goto done;}for(int t=0;t<5;t++)scores[t]/=z;ret=1;}
 done:for(int i=0;i<nf;i++)free(fs[i].a);return ret;
}
/* Cached local result: exact structural signature, no hash-only proof reuse. */
#define CN 3000
#define KN 256
typedef struct{uint64_t hash,age;int n,key[KN];double scores[5];uint8_t mask;} Cache;
static Cache cache[CN];static uint64_t age;
static int target(Board *a,int j,const double *weights,const int *remain,double end,double *scores,uint8_t *mask){int vars[V],cs[16],nv,nc;if(!cluster(a,j,vars,&nv,cs,&nc))return 0;int key[KN],nk=0;key[nk++]=a->mode;key[nk++]=a->w;key[nk++]=a->h;key[nk++]=j;key[nk++]=nc;for(int i=0;i<nc;i++){key[nk++]=a->c[cs[i]].id;key[nk++]=a->c[cs[i]].clue;key[nk++]=a->c[cs[i]].n;for(int k=0;k<a->c[cs[i]].n;k++)key[nk++]=a->c[cs[i]].v[k];}key[nk++]=nv;for(int i=0;i<nv;i++){key[nk++]=vars[i];key[nk++]=a->d[vars[i]];}if(remain)for(int i=0;i<5;i++)key[nk++]=remain[i];uint64_t h=14695981039346656037ULL;for(int i=0;i<nk;i++)h=(h^(uint32_t)key[i])*1099511628211ULL;Cache *slot=&cache[0];if(remain){for(int i=0;i<CN;i++){Cache *c=&cache[i];if(c->age<slot->age)slot=c;if(c->age&&c->hash==h&&c->n==nk&&!memcmp(c->key,key,nk*sizeof(int))){c->age=++age;memcpy(scores,c->scores,5*sizeof(double));*mask=c->mask;return 1;}}}
 int ret=eliminate(a,j,vars,nv,cs,nc,weights,end,scores,mask);if(ret==1&&remain){slot->age=++age;slot->hash=h;slot->n=nk;memcpy(slot->key,key,nk*sizeof(int));memcpy(slot->scores,scores,5*sizeof(double));slot->mask=*mask;}return ret;}
int cw_type_refine(int w,int h,int mode,const int16_t *b,uint8_t *d,const int32_t *counts,double *scores,uint8_t *available,int ms){if(!counts)return 0;Board *a=makeboard(w,h,mode,b,d);if(!a)return 0;int nh=0,rem[5]={0},rank[N],nr=0;for(int i=0;i<a->n;i++)nh+=b[i]==COVERED;rem[0]=nh;for(int t=1;t<5;t++){rem[t]=counts[t-1];rem[0]-=rem[t];}for(int i=0;i<a->n;i++)if(b[i]==COVERED){int t=one(d[i]);if(t>=0)rem[t]--;else if(!(d[i]&1))rank[nr++]=i;}for(int t=0;t<5;t++)if(rem[t]<0){free(a);return -1;}
 for(int i=1;i<nr;i++){int j=rank[i],k=i,score=pc(d[j])*16-a->adj[j].n;while(k&&pc(d[rank[k-1]])*16-a->adj[rank[k-1]].n>score){rank[k]=rank[k-1];k--;}rank[k]=j;}
 double weights[5],end=nowms()+ms;for(int t=0;t<5;t++)weights[t]=fmax(1e-4,(double)rem[t]/fmax(1,nh));int done=0;for(int k=0;k<nr&&nowms()<end;k++){int j=rank[k];double p[5];uint8_t m=0;int r=target(a,j,weights,rem,MIN(end,nowms()+40),p,&m);if(r<0||(r&&!(d[j]&m))){free(a);return -1;}if(r){d[j]&=m;memcpy(scores+5*j,p,sizeof(p));available[j]=1;done++;}}free(a);return done;}
/* Same low-risk neighborhood selection and blend as accurateRisk. */
int cw_risk_refine(int w,int h,int mode,const int16_t *b,uint8_t *d,double *risk,const double *weights,int ms){Board *a=makeboard(w,h,mode,b,d);if(!a)return 0;int rank[N],nr=0;for(int i=0;i<a->n;i++)if(b[i]==COVERED&&(d[i]&1)&&(d[i]&30)&&a->adj[i].n)rank[nr++]=i;for(int i=1;i<nr;i++){int j=rank[i],k=i;while(k&&risk[rank[k-1]]>risk[j]){rank[k]=rank[k-1];k--;}rank[k]=j;}double end=nowms()+ms;int done=0;for(int k=0;k<nr&&k<22&&nowms()<end;k++){int j=rank[k];double p[5];uint8_t m;int r=target(a,j,weights,NULL,MIN(end,nowms()+65),p,&m);if(r<0||(r&&!(d[j]&m))){free(a);return -1;}if(r){d[j]&=m;done++;if(d[j]==1){risk[j]=0;break;}if(!(d[j]&1))risk[j]=1;else{double q=fmax(1e-6,fmin(1-1e-6,1-p[0]));risk[j]=fmax(risk[j]*.45+q*.55,fmin(q,risk[j]));}}}free(a);return done;}
/* Public pure function for independent reference tests, single target. */
int cw_local_test(int w,int h,int mode,const int16_t *b,uint8_t *d,int j,const double *weights,double *scores,uint8_t *mask){Board *a=makeboard(w,h,mode,b,d);if(!a)return 0;int r=target(a,j,weights,NULL,nowms()+10000,scores,mask);free(a);return r;}
/* Overlapping clue projection + joined-factor BP (accurateRisk). The original
 * two-clue join uses shared assignments rather than only shared mine counts. */
#define JMAX 22000
#define NN (N*8*8)
typedef struct{int a,b,sh,n,order,vs[16],ap[8],bp[8],sp[8],tp[8];double score;} Join;
typedef struct{int n,vs[9],clue,first,second,nt;uint32_t *tab;double msg[9][5];} BF;
typedef struct{int n;int f[8],k[8];} BA;
static uint32_t enc(const int *v,int n){uint32_t k=0;for(int i=0;i<n;i++)k|=(uint32_t)v[i]<<(3*i);return k;}
/* Enumerate a single clue's actual allowed tuple table (at most 5^8). */
/* Same mixed-radix tuple order, updating integer sums only on carry. */
static uint32_t *ctab(Board *a,const Clue *c,int *nt){
    int ts[8][5],sizes[8],p[8]={0},len=1,x=0,y=0;
    uint32_t code=0;
    *nt=0;
    for(int k=0;k<c->n;k++){
        sizes[k]=0;
        for(int t=0;t<5;t++)if(a->d[c->v[k]]&(1<<t))ts[k][sizes[k]++]=t;
        if(!sizes[k])return NULL;
        len*=sizes[k];int t=ts[k][0];x+=dx[t];y+=dy[t];code|=(uint32_t)t<<(3*k);
    }
    uint32_t *tab=malloc((size_t)len*sizeof(uint32_t));if(!tab)return NULL;
    for(int i=0;i<len;i++){
        if(allowed(a->mode,c->clue,x,y,code!=0))tab[(*nt)++]=code;
        for(int k=0;k<c->n;k++){
            int old=ts[k][p[k]],carry=++p[k]==sizes[k];
            if(carry)p[k]=0;
            int t=ts[k][p[k]];
            x+=dx[t]-dx[old];y+=dy[t]-dy[old];
            code^=(uint32_t)(old^t)<<(3*k);
            if(!carry)break;
        }
    }
    return tab;
}
static int proj(uint32_t code,const int *ix,int n){int key=0;for(int i=0;i<n;i++)key=key*5+((code>>(3*ix[i]))&7);return key;}
static uint32_t embed(uint32_t code,const int *ix,int n){uint32_t z=0;for(int i=0;i<n;i++)z|=((code>>(3*i))&7)<<(3*ix[i]);return z;}
static Join *makejoins(Board *a,int *nr,int cluster_only){Join *js=malloc((size_t)(NN)*sizeof(Join));if(!js)return NULL;*nr=0;for(int i=0;i<a->nc;i++){Clue *c=&a->c[i];uint8_t seen[N]={0};for(int v=0;v<c->n;v++){Adj ad=a->adj[c->v[v]];for(int k=0;k<ad.n;k++){int j=ad.c[k];if(j<=i||seen[j])continue;seen[j]=1;Clue *b=&a->c[j];Join q={.a=i,.b=j,.n=c->n};for(int x=0;x<c->n;x++){q.vs[x]=c->v[x];q.ap[x]=x;}for(int x=0;x<b->n;x++){int p=pos(q.vs,q.n,b->v[x]);if(p>=0){q.sp[q.sh]=p;q.tp[q.sh++]=x;}else{p=q.n;q.vs[q.n++]=b->v[x];}q.bp[x]=p;}if(q.sh<2||c->raw+b->raw>(cluster_only?100000:45000)||(cluster_only&&q.n>9))continue;q.score=cluster_only?q.sh*10-q.n-log2(c->raw+b->raw+1)*.25:-(double)(c->raw+b->raw);q.order=*nr;js[(*nr)++]=q;}}}return js;}
static int joincmp(const void *a,const void *b){const Join *x=a,*y=b;if(x->score>y->score)return -1;if(x->score<y->score)return 1;return x->order-y->order;}
int cw_pair_proof(int w,int h,int mode,const int16_t *b,uint8_t *d,int ms){Board *a=makeboard(w,h,mode,b,d);if(!a)return 0;int nr=0,done=0;Join *js=makejoins(a,&nr,0);if(!js){free(a);return 0;}qsort(js,nr,sizeof(Join),joincmp);double end=nowms()+ms;
 for(int pass=0;pass<2&&nowms()<end;pass++){int changed=0;for(int j=0;j<nr&&nowms()<end;j++){Join *q=&js[j];Clue *x=&a->c[q->a],*y=&a->c[q->b];int nx,ny;uint32_t *tx=ctab(a,x,&nx),*ty=ctab(a,y,&ny);if(!tx||!ty){free(tx);free(ty);continue;}int size=1;for(int k=0;k<q->sh;k++)size*=5;uint64_t *px=calloc((size_t)size,sizeof(uint64_t)),*py=calloc((size_t)size,sizeof(uint64_t));if(!px||!py){free(px);free(py);free(tx);free(ty);continue;}for(int k=0;k<nx;k++){uint32_t z=tx[k];uint64_t v=0;for(int i=0;i<x->n;i++)v|=1ULL<<(i*5+((z>>(3*i))&7));px[proj(z,q->sp,q->sh)]|=v;}for(int k=0;k<ny;k++){uint32_t z=ty[k];uint64_t v=0;for(int i=0;i<y->n;i++)v|=1ULL<<(i*5+((z>>(3*i))&7));py[proj(z,q->tp,q->sh)]|=v;}uint64_t sx=0,sy=0;for(int k=0;k<size;k++)if(px[k]&&py[k]){sx|=px[k];sy|=py[k];}free(px);free(py);free(tx);free(ty);if(!sx||!sy){free(js);free(a);return -1;}for(int i=0;i<x->n;i++){int v=x->v[i];uint8_t m=d[v]&(uint8_t)((sx>>(5*i))&31);if(!m){free(js);free(a);return -1;}changed|=m!=d[v];d[v]=m;}for(int i=0;i<y->n;i++){int v=y->v[i];uint8_t m=d[v]&(uint8_t)((sy>>(5*i))&31);if(!m){free(js);free(a);return -1;}changed|=m!=d[v];d[v]=m;}done++;}if(!changed)break;}
 free(js);free(a);return done;}
static void bnorm(double *a,int m){double z=0;for(int t=0;t<5;t++){a[t]=m&(1<<t)?fmax(1e-18,a[t]):0;z+=a[t];}if(z)for(int t=0;t<5;t++)a[t]/=z;}
static void belief(BF *fs,BA *adj,const uint8_t *d,const double *weights,int v,int except,double *out){memcpy(out,weights,5*sizeof(double));bnorm(out,d[v]);BA a=adj[v];for(int i=0;i<a.n;i++){if(a.f[i]==except)continue;double *m=fs[a.f[i]].msg[a.k[i]];for(int t=0;t<5;t++)out[t]*=m[t];bnorm(out,d[v]);}}
/* Single clue exact sum convolution (all outgoing messages). */
#define GRID (17*17*2)
static int gi(int x,int y,int u){return ((x+8)*17+y+8)*2+u;}
/* Only (0,0) can have used==0. Keep all used==1 states, including
 * zero-weight prefixes, because outgoing messages may need their suffix.
 * The x,y,used,type traversal and arithmetic order of reachable states
 * are identical to the scalar reference. */
static int single_out(BF *f,int mode,double inc[9][5],double out[9][5]){
    double fw[9][GRID]={{0}},bw[9][GRID]={{0}};
    const int origin=gi(0,0,0);
    const int offsets[5]={0,34,-34,2,-2};
    fw[0][origin]=1;
    for(int k=0;k<f->n;k++)for(int x=-k;x<=k;x++){
        int lim=k-abs(x);
        for(int y=-lim;y<=lim;y++){
            int p=gi(x,y,0);
            for(int u=(x||y)?1:0;u<2;u++){
                double v=fw[k][p+u];if(!v)continue;
                if(inc[k][0])fw[k+1][p+u]+=v*inc[k][0];
                for(int t=1;t<5;t++)if(inc[k][t])fw[k+1][p+1+offsets[t]]+=v*inc[k][t];
            }
        }
    }
    int k=f->n;double total=0;
    for(int x=-k;x<=k;x++){
        int lim=k-abs(x);
        for(int y=-lim;y<=lim;y++)for(int u=(x||y)?1:0;u<2;u++)if(allowed(mode,f->clue,x,y,u)){
            int p=gi(x,y,u);bw[k][p]=1;total+=fw[k][p];
        }
    }
    if(!total)return 0;
    for(k=f->n-1;k>=0;k--)for(int x=-k;x<=k;x++){
        int lim=k-abs(x);
        for(int y=-lim;y<=lim;y++){
            int p=gi(x,y,0);
            for(int u=(x||y)?1:0;u<2;u++){
                int j=p+u;double q=bw[k+1][j],v=fw[k][j];
                bw[k][j]+=q*inc[k][0];out[k][0]+=q*v;
                for(int t=1;t<5;t++){
                    q=bw[k+1][p+1+offsets[t]];
                    bw[k][j]+=q*inc[k][t];out[k][t]+=q*v;
                }
            }
        }
    }
    return 1;
}
/* Persist messages only when factor identity and domain signature match. */
#define BCACHE 2048
typedef struct{uint64_t hash,age;int key[24],n;double m[9][5];} BC;
static BC bcache[BCACHE];static uint64_t bclock;
static uint64_t message_key(const Board *a,const BF *f,int *key,int *n){*n=0;key[(*n)++]=a->mode;key[(*n)++]=a->w;key[(*n)++]=a->h;key[(*n)++]=f->first;key[(*n)++]=f->second;key[(*n)++]=f->clue;for(int i=0;i<f->n;i++){key[(*n)++]=f->vs[i];key[(*n)++]=a->d[f->vs[i]];}uint64_t hash=14695981039346656037ULL;for(int i=0;i<*n;i++)hash=(hash^(uint32_t)key[i])*1099511628211ULL;return hash;}
static void message_load(const Board *a,BF *f){int key[24],n;uint64_t hash=message_key(a,f,key,&n);for(int i=0;i<BCACHE;i++){BC *c=&bcache[i];if(c->age&&c->hash==hash&&c->n==n&&!memcmp(c->key,key,n*sizeof(int))){memcpy(f->msg,c->m,sizeof(f->msg));return;}}for(int j=0;j<f->n;j++){for(int t=0;t<5;t++)f->msg[j][t]=1;bnorm(f->msg[j],a->d[f->vs[j]]);}}
static void message_save(const Board *a,const BF *f){int key[24],n,slot=0;uint64_t hash=message_key(a,f,key,&n);for(int i=0;i<BCACHE;i++){BC *c=&bcache[i];if(c->age&&c->hash==hash&&c->n==n&&!memcmp(c->key,key,n*sizeof(int))){slot=i;break;}if(c->age<bcache[slot].age)slot=i;}BC *c=&bcache[slot];c->hash=hash;c->n=n;c->age=++bclock;memcpy(c->key,key,n*sizeof(int));memcpy(c->m,f->msg,sizeof(c->m));}
void cw_message_reset(void){memset(bcache,0,sizeof(bcache));bclock=0;}
int cw_cluster_bp(int w,int h,int mode,const int16_t *b,uint8_t *d,const int32_t *counts,double *risk,double *weights_out,int ms){Board *a=makeboard(w,h,mode,b,d);if(!a||!counts){free(a);return 0;}int nh=0,nr=0,nf=0,ret=0;double weights[5],cap[5];for(int j=0;j<a->n;j++)nh+=b[j]==COVERED;if(!nh){free(a);return 0;}cap[0]=nh;for(int t=1;t<5;t++){cap[t]=counts[t-1];cap[0]-=cap[t];}for(int t=0;t<5;t++)weights[t]=fmax(1e-8,cap[t]/nh);memcpy(weights_out,weights,sizeof(weights));double start=nowms(),end=start+ms,merge_end=MIN(end,start+fmax(180,ms*.38)),bp_end=MIN(end-80,start+fmax(150,ms*.58));Join *js=makejoins(a,&nr,1);BF *fs=calloc((size_t)N,sizeof(BF));BA *adj=calloc((size_t)N,sizeof(BA));uint8_t used[N]={0};if(!js||!fs||!adj)goto done;qsort(js,nr,sizeof(Join),joincmp);
 for(int i=0;i<nr&&nowms()<merge_end;i++){Join *q=&js[i];if(used[q->a]||used[q->b])continue;Clue *x=&a->c[q->a],*y=&a->c[q->b];int nx,ny;uint32_t *tx=ctab(a,x,&nx),*ty=ctab(a,y,&ny);if(!tx||!ty){free(tx);free(ty);continue;}int size=1;for(int k=0;k<q->sh;k++)size*=5;int *head=calloc((size_t)size,sizeof(int)),*next=malloc((size_t)ny*sizeof(int));uint32_t *tab=malloc(JMAX*sizeof(uint32_t));if(!head||(!next&&ny)||!tab){free(head);free(next);free(tab);free(tx);free(ty);continue;}for(int k=ny-1;k>=0;k--){int key=proj(ty[k],q->tp,q->sh);next[k]=head[key];head[key]=k+1;}int nt=0,abort=0;for(int k=0;k<nx&&!abort;k++){if((k&255)==0&&nowms()>merge_end){abort=1;break;}int key=proj(tx[k],q->sp,q->sh);for(int j=head[key];j;j=next[j-1]){if(nt==JMAX){abort=1;break;}tab[nt++]=embed(tx[k],q->ap,x->n)|embed(ty[j-1],q->bp,y->n);}}free(head);free(next);free(tx);free(ty);if(abort){free(tab);continue;}if(!nt){free(tab);ret=-1;goto done;}uint8_t support[9]={0};for(int k=0;k<nt;k++)for(int j=0;j<q->n;j++)support[j]|=1<<((tab[k]>>(3*j))&7);for(int j=0;j<q->n;j++){d[q->vs[j]]&=support[j];if(!d[q->vs[j]]){free(tab);ret=-1;goto done;}}BF *f=&fs[nf++];f->n=q->n;memcpy(f->vs,q->vs,q->n*sizeof(int));f->first=x->id;f->second=y->id;f->clue=x->clue;f->tab=tab;f->nt=nt;used[q->a]=used[q->b]=1;}
 for(int j=0;j<a->n;j++)if(b[j]==COVERED&&d[j]==1)goto done;
 for(int i=0;i<a->nc;i++)if(!used[i]){Clue *c=&a->c[i];BF *f=&fs[nf++];f->n=c->n;memcpy(f->vs,c->v,c->n*sizeof(int));f->clue=c->clue;f->first=c->id;f->second=-1;}
 for(int i=0;i<nf;i++){BF *f=&fs[i];message_load(a,f);for(int k=0;k<f->n;k++){BA *l=&adj[f->vs[k]];if(l->n>=8){ret=0;goto done;}l->f[l->n]=i;l->k[l->n++]=k;}}
 for(int pass=0;pass<22&&nowms()<bp_end;pass++){double delta=0;int complete=1;for(int i=0;i<nf;i++){if(nowms()>bp_end){complete=0;break;}BF *f=&fs[i];double inc[9][5]={{0}},out[9][5]={{0}};for(int k=0;k<f->n;k++)belief(fs,adj,d,weights,f->vs[k],i,inc[k]);if(f->tab){for(int k=0;k<f->nt;k++){uint32_t code=f->tab[k];double v=1;int ts[9];for(int j=0;j<f->n;j++){ts[j]=(code>>(3*j))&7;v*=inc[j][ts[j]];}if(v)for(int j=0;j<f->n;j++)out[j][ts[j]]+=v/inc[j][ts[j]];}}else if(!single_out(f,mode,inc,out))continue;for(int j=0;j<f->n;j++){bnorm(out[j],d[f->vs[j]]);for(int t=0;t<5;t++){double v=.55*out[j][t]+.45*f->msg[j][t];delta=fmax(delta,fabs(v-f->msg[j][t]));f->msg[j][t]=v;}}}if(!complete)break;ret++;double ex[5]={0},err=0,z=0;for(int j=0;j<a->n;j++)if(b[j]==COVERED){double p[5];belief(fs,adj,d,weights,j,-1,p);for(int t=0;t<5;t++)ex[t]+=p[t];}for(int t=0;t<5;t++){err=fmax(err,fabs(cap[t]-ex[t]));weights[t]*=exp(fmax(-.6,fmin(.6,log((cap[t]+.1)/(ex[t]+.1))*.65)));z+=weights[t];}for(int t=0;t<5;t++)weights[t]=fmax(1e-14,weights[t]/z);if(delta<.002&&err<.3)break;}
 for(int i=0;i<nf;i++)message_save(a,&fs[i]);for(int j=0;j<a->n;j++)if(b[j]==COVERED&&(d[j]&1)&&(d[j]&30)){double p[5];belief(fs,adj,d,weights,j,-1,p);double q=fmax(1e-7,fmin(1-1e-7,1-p[0])),logit=log(q/(1-q)),old=risk[j];if(isfinite(old)&&old>0&&old<1)logit=.8*logit+.2*log(old/(1-old));risk[j]=1/(1+exp(-logit/(adj[j].n>1?1.25:1)));}memcpy(weights_out,weights,sizeof(weights));
 done:if(fs)for(int i=0;i<nf;i++)free(fs[i].tab);free(fs);free(adj);free(js);free(a);(void)end;return ret;
}
int64_t cw_clock_ms(void){return (int64_t)nowms();}
/* Direct port of regionPlan/regionRun/regionEnhance from the reference engine.
 * Forward bucket elimination plus backward contexts. No approximate score is
 * used to prove support unless every factor in a component was included. */
#define R_LIMIT 180000
#define R_STORED 2000000
#define R_WORK 6500000
#define R_CACHE 40
#define R_SCOPE 32 /* with at least 2 states, R_LIMIT allows <=17 variables */
typedef struct {int n,v[R_SCOPE],stride[R_SCOPE],len,kind;double *a,*ctx;} RF;
typedef struct {int v,n, *near,out,len,nd,dim[R_SCOPE],*inc;} RB;
typedef struct {int nv,nf,nb,stored,work,cap,refs,ids[N],sz[N],vals[N][5],unary[N]; RF *f; RB *b;} RP;
static void rfree(RP *p){if(!p)return;for(int i=0;i<p->nf;i++){free(p->f[i].a);free(p->f[i].ctx);}for(int i=0;i<p->nb;i++){free(p->b[i].near);free(p->b[i].inc);}free(p->f);free(p->b);free(p);}
static int rfactor(RP *p,const int *v,int n,int kind){if(n>R_SCOPE||p->nf==p->cap)return -1;int len=1;for(int k=0;k<n;k++){if(p->sz[v[k]]<1||len>R_LIMIT/p->sz[v[k]])return -1;len*=p->sz[v[k]];}if(p->stored>R_STORED-len)return -1;RF *f=&p->f[p->nf];f->n=n;f->kind=kind;f->len=len;int s=1;for(int k=0;k<n;k++){f->v[k]=v[k];f->stride[k]=s;s*=p->sz[v[k]];}f->a=calloc((size_t)len,sizeof(double));if(!f->a)return -1;p->stored+=len;return p->nf++;}
static RP *rplan(Board *a,const int *ids,int nv,const int *cs,int nc,double deadline,int *status){*status=0;RP *p=calloc(1,sizeof(*p));if(!p)return NULL;p->nv=nv;p->cap=nc+2*nv;p->f=calloc(p->cap,sizeof(RF));p->b=calloc(nv,sizeof(RB));int *active=malloc((size_t)p->cap*sizeof(int)),*near=malloc((size_t)p->cap*sizeof(int));uint8_t left[N]={0};if(!p->f||!p->b||!active||!near)goto fail;memcpy(p->ids,ids,nv*sizeof(int));for(int k=0;k<nv;k++){int v=ids[k];left[v]=1;for(int t=0;t<5;t++)if(a->d[v]&(1<<t))p->vals[v][p->sz[v]++]=t;}
 for(int k=0;k<nc;k++){if(nowms()>deadline)goto fail;Clue *c=&a->c[cs[k]];int id=rfactor(p,c->v,c->n,0);if(id<0)goto fail;RF *f=&p->f[id];int ok=fill_clue_factor(f->a,f->len,f->v,f->n,p->sz,p->vals,a->mode,c->clue,deadline,1);if(ok<0)goto fail;if(!ok){*status=-1;goto fail;}}
 for(int k=0;k<nv;k++){int v=ids[k],id=rfactor(p,&v,1,1);if(id<0)goto fail;p->unary[v]=id;}int na=p->nf;for(int k=0;k<na;k++)active[k]=k;
 for(int step=0;step<nv;step++){if(nowms()>deadline)goto fail;int best=-1,cost=R_LIMIT+1,bs[R_SCOPE],bn=0;for(int k=0;k<nv;k++){int v=ids[k];if(!left[v])continue;int scope[R_SCOPE],ns=0,c=1;uint8_t seen[N]={0};for(int i=0;i<na&&c<=R_LIMIT;i++){RF *f=&p->f[active[i]];if(pos(f->v,f->n,v)<0)continue;for(int j=0;j<f->n;j++){int u=f->v[j];if(seen[u])continue;seen[u]=1;if(ns==R_SCOPE||c>R_LIMIT/p->sz[u]){c=R_LIMIT+1;break;}scope[ns++]=u;c*=p->sz[u];}}if(c<cost){best=v;cost=c;bn=ns;memcpy(bs,scope,ns*sizeof(int));}}if(best<0)goto fail;left[best]=0;int nn=0;for(int k=0;k<na;k++)if(pos(p->f[active[k]].v,p->f[active[k]].n,best)>=0)near[nn++]=active[k];if((int64_t)p->work+(int64_t)cost*(nn+2)>R_WORK)goto fail;p->work+=cost*(nn+2);int ns=0;for(int j=0;j<bn;j++)if(bs[j]!=best)bs[ns++]=bs[j];int out=rfactor(p,bs,ns,2);if(out<0)goto fail;bs[ns++]=best;RB *b=&p->b[p->nb++];b->v=best;b->n=nn;b->out=out;b->nd=ns;b->len=cost;b->near=malloc(nn*sizeof(int));b->inc=calloc((size_t)nn*ns,sizeof(int));if(!b->near||!b->inc)goto fail;memcpy(b->near,near,nn*sizeof(int));for(int j=0;j<ns;j++){b->dim[j]=p->sz[bs[j]];for(int q=0;q<nn;q++){RF *f=&p->f[near[q]];int z=pos(f->v,f->n,bs[j]);if(z>=0)b->inc[j*nn+q]=f->stride[z];}}int j=0;for(int k=0;k<na;k++)if(pos(p->f[active[k]].v,p->f[active[k]].n,best)<0)active[j++]=active[k];active[j++]=out;na=j;}
 free(active);free(near);*status=1;return p;
 fail:free(active);free(near);rfree(p);return NULL;}
static int rnorm(double *a,int n){double mx=0;for(int i=0;i<n;i++)if(a[i]>mx)mx=a[i];if(!mx)return 0;for(int i=0;i<n;i++)a[i]/=mx;return 1;}
static void radvance(RB *b,int *idx,int *p){for(int k=0;k<b->nd;k++){const int *inc=b->inc+k*b->n;if(++p[k]<b->dim[k]){for(int q=0;q<b->n;q++)idx[q]+=inc[q];break;}p[k]=0;int dim=b->dim[k]-1;for(int q=0;q<b->n;q++)idx[q]-=inc[q]*dim;}}
static int rrun(RP *p,const double *weights,double *scores,double deadline){int ret=0;int *idx=malloc(p->cap*sizeof(int));if(!idx)return 0;for(int i=0;i<p->nf;i++){free(p->f[i].ctx);p->f[i].ctx=NULL;}for(int k=0;k<p->nv;k++){int v=p->ids[k];RF *f=&p->f[p->unary[v]];for(int j=0;j<f->len;j++)f->a[j]=fmax(1e-4,weights[p->vals[v][j]]);}
 for(int k=0;k<p->nb;k++){RB *b=&p->b[k];RF *o=&p->f[b->out];int ps[R_SCOPE]={0};memset(idx,0,b->n*sizeof(int));memset(o->a,0,o->len*sizeof(double));const double *values[3*N];for(int q=0;q<b->n;q++)values[q]=p->f[b->near[q]].a;int oi=0;for(int i=0;i<b->len;i++){if(!(i&4095)&&nowms()>deadline)goto done;double z=1;for(int q=0;q<b->n;q++){z*=values[q][idx[q]];if(!z)break;}o->a[oi]+=z;if(++oi==o->len)oi=0;radvance(b,idx,ps);}if(!rnorm(o->a,o->len)){ret=-1;goto done;}}
 for(int k=p->nb-1;k>=0;k--){RB *b=&p->b[k];RF *o=&p->f[b->out];if(!o->ctx){if(o->len!=1)goto done;o->ctx=malloc(sizeof(double));if(!o->ctx)goto done;o->ctx[0]=1;}for(int j=0;j<b->n;j++){RF *f=&p->f[b->near[j]];if(f->kind==2){f->ctx=calloc(f->len,sizeof(double));if(!f->ctx)goto done;}}double q[5]={0};int ps[R_SCOPE]={0};memset(idx,0,b->n*sizeof(int));const double *values[3*N];double *ctx[3*N];int cn=0,child[3*N];for(int j=0;j<b->n;j++){RF *f=&p->f[b->near[j]];values[j]=f->a;ctx[j]=f->ctx;if(f->kind==2)child[cn++]=j;}int oi=0,ti=0;
  for(int i=0;i<b->len;i++){if(!(i&4095)&&nowms()>deadline)goto done;double z=o->ctx[oi];if(z){int zeros=0;for(int j=0;j<b->n;j++){double x=values[j][idx[j]];if(x)z*=x;else zeros++;}if(!zeros)q[ti]+=z;for(int k=0;k<cn;k++){int j=child[k];double x=values[j][idx[j]];if(!zeros)ctx[j][idx[j]]+=z/x;else if(zeros==1&&!x)ctx[j][idx[j]]+=z;}}if(++oi==o->len){oi=0;ti++;}radvance(b,idx,ps);}double sum=0;for(int t=0;t<p->sz[b->v];t++)sum+=q[t];if(!sum){ret=-1;goto done;}memset(scores+5*b->v,0,5*sizeof(double));for(int t=0;t<p->sz[b->v];t++)scores[5*b->v+p->vals[b->v][t]]=q[t]/sum;for(int j=0;j<b->n;j++){RF *f=&p->f[b->near[j]];if(f->kind==2&&!rnorm(f->ctx,f->len)){ret=-1;goto done;}}free(o->ctx);o->ctx=NULL;}
 ret=1;done:for(int i=0;i<p->nf;i++){free(p->f[i].ctx);p->f[i].ctx=NULL;}free(idx);return ret;}
typedef struct{int *key,n;uint64_t hash,age;RP *p;} RC;
static RC rcache[R_CACHE];static uint64_t rage,rhits;
static RP *rget(Board *a,int *ids,int nv,int *cs,int nc,double deadline,int *status,int *owned){int key[N*12+2],n=0;key[n++]=a->mode;key[n++]=nv;for(int k=0;k<nv;k++){key[n++]=ids[k];key[n++]=a->d[ids[k]];}for(int k=0;k<nc;k++){Clue *c=&a->c[cs[k]];key[n++]=c->clue;key[n++]=c->n;for(int j=0;j<c->n;j++)key[n++]=c->v[j];}uint64_t h=14695981039346656037ULL;for(int k=0;k<n;k++)h=(h^(uint32_t)key[k])*1099511628211ULL;int slot=-1;for(int i=0;i<R_CACHE;i++){RC *c=&rcache[i];if((!c->p||!c->p->refs)&&(slot<0||c->age<rcache[slot].age))slot=i;if(c->age&&c->hash==h&&c->n==n&&!memcmp(c->key,key,n*sizeof(int))){c->age=++rage;rhits++;*status=c->p?1:0;*owned=0;if(c->p)c->p->refs++;return c->p;}}RP *p=rplan(a,ids,nv,cs,nc,deadline,status);*owned=1;/* Cache only complete small plans or a bounded cutoff, like the reference. */if(slot>=0&&*status>=0&&(!p||p->stored<90000)){int *copy=malloc(n*sizeof(int));if(copy){memcpy(copy,key,n*sizeof(int));RC *c=&rcache[slot];free(c->key);rfree(c->p);*c=(RC){copy,n,h,++rage,p};*owned=0;if(p)p->refs++;}}return p;}
static int ricmp(const void *a,const void *b){return *(const int*)a-*(const int*)b;}
typedef struct{int nv,nc,*ids,*cs;RP *p;int owned;} RG;
static int rgcmp(const void *a,const void *b){const RG *x=a,*y=b;return x->nv!=y->nv?x->nv-y->nv:x->ids[0]-y->ids[0];}
/* Match reference's regionEnhance final use: preserve earlier uncertain risks,
 * but retain new proven domains and calibrated typed scores. */
int cw_region_enhance(int w,int h,int mode,const int16_t *b,uint8_t *d,const int32_t *counts,const double *risk,double *scores,uint8_t *available,int ms){if(ms<80)return 0;Board *a=makeboard(w,h,mode,b,d);if(!a)return 0;double end=nowms()+ms;RG *g=calloc(a->n,sizeof(RG));double *last=calloc(a->n*5,sizeof(double)),*cur=calloc(a->n*5,sizeof(double));uint8_t seen[N]={0},sc[N]={0};int ng=0,nh=0,ret=0,rounds=0,owner[N];for(int j=0;j<a->n;j++)owner[j]=-1;if(!g||!last||!cur)goto cleanup;for(int j=0;j<a->n;j++)if(b[j]==COVERED){nh++;if(d[j]<=1||seen[j]||!a->adj[j].n)continue;int ids[N],cs[N],nv=1,nc=0;ids[0]=j;seen[j]=1;for(int k=0;k<nv;k++){Adj ad=a->adj[ids[k]];for(int z=0;z<ad.n;z++){int i=ad.c[z];if(sc[i])continue;sc[i]=1;cs[nc++]=i;Clue *c=&a->c[i];for(int t=0;t<c->n;t++)if(!seen[c->v[t]]){seen[c->v[t]]=1;ids[nv++]=c->v[t];}}}RG *x=&g[ng++];x->nv=nv;x->nc=nc;x->ids=malloc(nv*sizeof(int));x->cs=malloc(nc*sizeof(int));if(!x->ids||!x->cs)goto cleanup;qsort(ids,nv,sizeof(int),ricmp);qsort(cs,nc,sizeof(int),ricmp);memcpy(x->ids,ids,nv*sizeof(int));memcpy(x->cs,cs,nc*sizeof(int));}qsort(g,ng,sizeof(RG),rgcmp);
 for(int i=0;i<ng&&nowms()<end-70;i++){RG *x=&g[i];int s=0;/* retain cached plans for this call: cache entries cannot be evicted while in use */x->p=rget(a,x->ids,x->nv,x->cs,x->nc,MIN(end-50,nowms()+100),&s,&x->owned);if(s<0){ret=-1;goto cleanup;}if(x->p){for(int k=0;k<x->nv;k++)owner[x->ids[k]]=i;}}
 double cap[5]={0},weight[5],total=0;if(!counts)goto cleanup;for(int t=1;t<5;t++){cap[t]=counts[t-1];total+=cap[t];}cap[0]=nh-total;if(cap[0]<0){ret=-1;goto cleanup;}for(int t=0;t<5;t++)weight[t]=fmax(1e-4,cap[t]/fmax(1,nh));
 for(int it=0;it<10&&nowms()<end-20;it++){int ok=1,any=0;for(int i=0;i<ng;i++)if(g[i].p){any=1;int r=rrun(g[i].p,weight,cur,end);if(r<0){ret=-1;goto cleanup;}if(!r){ok=0;break;}}if(!ok||!any)break;memcpy(last,cur,a->n*5*sizeof(double));rounds++;double expct[5]={0};for(int j=0;j<a->n;j++)if(b[j]==COVERED){if(owner[j]>=0){for(int t=0;t<5;t++)expct[t]+=cur[5*j+t];continue;}double z=0,prob=isfinite(risk[j])?risk[j]:1-weight[0],s[5]={0};if(!a->adj[j].n){for(int t=0;t<5;t++)if(d[j]&(1<<t))z+=weight[t];for(int t=0;t<5;t++)if(d[j]&(1<<t))s[t]=weight[t]/z;}else{if(d[j]&1)s[0]=d[j]==1?1:1-prob;for(int t=1;t<5;t++)if(d[j]&(1<<t))z+=weight[t];if(z)for(int t=1;t<5;t++)if(d[j]&(1<<t))s[t]=(1-s[0])*weight[t]/z;}for(int t=0;t<5;t++)expct[t]+=s[t];}double err=0,z=0;for(int t=0;t<5;t++){err=fmax(err,fabs(expct[t]-cap[t]));weight[t]*=exp(fmax(-.6,fmin(.6,.7*log((cap[t]+.1)/(expct[t]+.1)))));z+=weight[t];}for(int t=0;t<5;t++)weight[t]=fmax(1e-4,weight[t]/z);if(err<.3)break;}
 if(rounds){for(int j=0;j<a->n;j++)if(owner[j]>=0){int mask=0;for(int t=0;t<5;t++)if(last[5*j+t]>0)mask|=1<<t;if(g[owner[j]].nv<=60){if(!(d[j]&mask)){ret=-1;goto cleanup;}d[j]&=mask;}memcpy(scores+5*j,last+5*j,5*sizeof(double));available[j]=1;ret++;}}
 cleanup:if(g)for(int k=0;k<ng;k++){if(g[k].owned)rfree(g[k].p);else if(g[k].p)g[k].p->refs--;free(g[k].ids);free(g[k].cs);}free(g);free(last);free(cur);free(a);return ret;}
/* Reference localInfer: total-only component histograms, calibrated BP, and
 * focused failed-literal checks. No typed heuristic is substituted at this step. */
#define L_SMALL 12
#define L_KEY 256
#define L_CACHE 768
typedef struct{int l;uint32_t a[13],b[12][13];uint8_t t[12];} LH;
typedef struct{int key[L_KEY],nk;uint64_t age,hash;int status;LH h;} LC;
static LC lcache[L_CACHE];static uint64_t lage,l_hits,l_hard;
typedef struct{int n,ids[N],nc,cs[N];LH hist;int done;} LG;
/* Cache full support using the exact ordered domain tuple; independent of the
 * current component. Integer vector convolution avoids materializing 5^8 tables. */
typedef struct{uint64_t key;uint8_t sup[8],ok,valid;} LS;
#define LSUP 65536
static LS lsup[LSUP];
static int lsupport(Board *a,Clue *c,const uint8_t *d,uint8_t *sup){uint64_t key=(uint64_t)(c->clue+64)|((uint64_t)a->mode<<8)|((uint64_t)c->n<<9);for(int k=0;k<c->n;k++)key|=(uint64_t)d[c->v[k]]<<(13+5*k);LS *e=&lsup[((key*0x9e3779b97f4a7c15ULL)^(key>>21))>>48];if(e->valid&&e->key==key){memcpy(sup,e->sup,8);return e->ok;}BF f={.n=c->n,.clue=c->clue};double in[9][5]={{0}},out[9][5]={{0}};for(int k=0;k<c->n;k++)for(int t=0;t<5;t++)in[k][t]=(d[c->v[k]]>>t)&1;int ok=single_out(&f,a->mode,in,out);memset(sup,0,8);if(ok)for(int k=0;k<c->n;k++)for(int t=0;t<5;t++)if(in[k][t]&&out[k][t]>0)sup[k]|=1<<t;*e=(LS){.key=key,.ok=ok,.valid=1};memcpy(e->sup,sup,8);return ok;}
static int lprop(Board *a,const int *cs,int nc,uint8_t *d,double end){int change=1;while(change){if(nowms()>end)return -1;change=0;for(int k=0;k<nc;k++){Clue *c=&a->c[cs[k]];uint8_t s[8];if(!lsupport(a,c,d,s))return 0;for(int j=0;j<c->n;j++){int v=c->v[j],m=d[v]&s[j];if(!m)return 0;if(m!=d[v]){d[v]=m;change=1;}}}}return 1;}
static int lwalk(Board *a,LG *g,uint8_t *d,LH *hist,double end,int *nodes,int limit,int exists){if(++*nodes>limit||nowms()>end)return -1;int p=lprop(a,g->cs,g->nc,d,end);if(p!=1)return p;int v=-1,best=10000;for(int i=0;i<g->n;i++){int j=g->ids[i],n=pc(d[j]);if(n>1){int z=n*10-a->adj[j].n;if(z<best){best=z;v=j;}}}if(v<0){if(exists)return 1;int k=0;for(int i=0;i<g->n;i++)k+=d[g->ids[i]]!=1;hist->a[k]++;for(int i=0;i<g->n;i++){uint8_t m=d[g->ids[i]];hist->t[i]|=m;if(m!=1)hist->b[i][k]++;}return 1;}for(int t=0;t<5;t++)if(d[v]&(1<<t)){uint8_t nd[N];memcpy(nd,d,a->n);nd[v]=1<<t;int ret=lwalk(a,g,nd,hist,end,nodes,limit,exists);if(ret<0)return -1;if(exists&&ret>0)return 1;}return exists?0:1;}
static int lkey(Board *a,LG *g,int *key){int n=0;if(g->n>12)return 0;key[n++]=a->mode;key[n++]=g->n;for(int j=0;j<g->n;j++)key[n++]=a->d[g->ids[j]];for(int k=0;k<g->nc;k++){Clue *c=&a->c[g->cs[k]];if(n+2+c->n>L_KEY)return 0;key[n++]=c->clue;key[n++]=c->n;for(int j=0;j<c->n;j++)key[n++]=pos(g->ids,g->n,c->v[j]);}return n;}
static int lcount(Board *a,LG *g,double deadline){if(g->n>12)return 0;int key[L_KEY],n=lkey(a,g,key);uint64_t h=14695981039346656037ULL;for(int j=0;j<n;j++)h=(h^(uint32_t)key[j])*1099511628211ULL;int slot=-1;for(int i=0;i<L_CACHE;i++){LC *c=&lcache[i];if(c->age&&n&&c->nk==n&&c->hash==h&&!memcmp(c->key,key,n*sizeof(int))){c->age=++lage;if(c->status==1){g->hist=c->h;l_hits++;}else l_hard++;return c->status;}if(slot<0||c->age<lcache[slot].age)slot=i;}if(nowms()>=deadline)return 0;uint8_t d[N];memcpy(d,a->d,a->n);int nodes=0;g->hist.l=g->n;int r=lwalk(a,g,d,&g->hist,MIN(deadline,nowms()+100),&nodes,18000,0);int ok=0;if(r>=0)for(int k=0;k<=g->n;k++)ok|=g->hist.a[k]!=0;int status=r<0?0:ok?1:-1;if(n&&slot>=0){LC *c=&lcache[slot];c->age=++lage;c->hash=h;c->nk=n;c->status=status;memcpy(c->key,key,n*sizeof(int));if(status==1)c->h=g->hist;}return status;}
static int lgcmp(const void *a,const void *b){const LG *x=a,*y=b;return x->n!=y->n?x->n-y->n:x->ids[0]-y->ids[0];}
static double logadd(double a,double b){if(a==-INFINITY)return b;if(b==-INFINITY)return a;if(a<b){double c=a;a=b;b=c;}return a+log1p(exp(b-a));}
static void lconv(double *a,double *b,double *out,int total,int kmax){for(int k=0;k<=total;k++)out[k]=-INFINITY;for(int i=0;i<=total;i++)if(isfinite(a[i]))for(int k=0;k<=kmax&&i+k<=total;k++)if(isfinite(b[k]))out[i+k]=logadd(out[i+k],a[i]+b[k]);}
static void lnorm(double *a,int m){double z=0;for(int t=0;t<5;t++){a[t]=(m&(1<<t))?fmax(1e-14,a[t]):0;z+=a[t];}if(z)for(int t=0;t<5;t++)a[t]/=z;}
static void lbelief(BF *fs,BA *adj,const uint8_t *d,double lambda,int j,int omit,double *p){p[0]=1;for(int t=1;t<5;t++)p[t]=lambda/4;lnorm(p,d[j]);BA a=adj[j];for(int k=0;k<a.n;k++)if(a.f[k]!=omit){double *q=fs[a.f[k]].msg[a.k[k]];for(int t=0;t<5;t++)p[t]*=q[t];lnorm(p,d[j]);}}
static void lfacts(Board *a,double *risk,uint8_t *exact){for(int j=0;j<a->n;j++)if(a->b[j]==COVERED){if(a->d[j]==1){risk[j]=0;exact[j]=1;}else if(!(a->d[j]&1)){risk[j]=1;exact[j]=1;}}}
static int lsafe(Board *a){for(int j=0;j<a->n;j++)if(a->b[j]==COVERED&&a->d[j]==1)return 1;return 0;}
static double lestimate(Board *a,LG *gs,int ng,const int *fr,int nf,BF *fs,BA *adj,double lambda,double *risk,uint8_t *exact){double expected=0;for(int i=0;i<ng;i++){LG *g=&gs[i];if(g->done){double w[13]={0},max=-INFINITY,z=0;for(int k=0;k<=g->n;k++)if(g->hist.a[k])max=fmax(max,log(g->hist.a[k])+k*log(lambda/4));for(int k=0;k<=g->n;k++)if(g->hist.a[k]){w[k]=exp(log(g->hist.a[k])+k*log(lambda/4)-max);z+=w[k];}for(int a=0;a<g->n;a++){int j=g->ids[a];if(!exact[j]){double q=0;for(int k=0;k<=g->n;k++)if(g->hist.a[k])q+=w[k]*(double)g->hist.b[a][k]/g->hist.a[k];risk[j]=fmax(.00001,fmin(.99999,q/z));}expected+=risk[j];}}else for(int k=0;k<g->n;k++){int j=g->ids[k];if(!exact[j]){double p[5];lbelief(fs,adj,a->d,lambda,j,-1,p);risk[j]=fmax(.00001,fmin(.99999,1-p[0]));}expected+=risk[j];}}for(int k=0;k<nf;k++){int j=fr[k];if(!exact[j]){double p[5];lbelief(fs,adj,a->d,lambda,j,-1,p);risk[j]=fmax(.00001,fmin(.99999,1-p[0]));}expected+=risk[j];}return expected;}
/* Return 2: exact total-only occupancy; 1: some result; -1 contradiction. */
int cw_local_infer(int w,int h,int mode,const int16_t *b,uint8_t *d,int total,double *risk,uint8_t *exact,int ms){Board *a=makeboard(w,h,mode,b,d);if(!a)return 0;double start=nowms(),end=start+fmax(150,ms),enum_end=MIN(end,start+fmax(75,fmin(450,ms*.35)));LG *gs=calloc(a->n,sizeof(LG));BF *fs=NULL;BA *adj=NULL;int fr[N],nf=0,ng=0,nlarge=0,nh=0,ret=1;uint8_t seen[N]={0},sc[N]={0};if(!gs){free(a);return 0;}for(int j=0;j<a->n;j++){if(b[j]!=COVERED)continue;nh++;if(d[j]==1||seen[j])continue;if(!a->adj[j].n){fr[nf++]=j;continue;}LG *g=&gs[ng++];g->ids[g->n++]=j;seen[j]=1;for(int k=0;k<g->n;k++){Adj ad=a->adj[g->ids[k]];for(int u=0;u<ad.n;u++){int i=ad.c[u];if(sc[i])continue;sc[i]=1;g->cs[g->nc++]=i;Clue *c=&a->c[i];for(int v=0;v<c->n;v++)if(!seen[c->v[v]]){seen[c->v[v]]=1;g->ids[g->n++]=c->v[v];}}}qsort(g->ids,g->n,sizeof(int),ricmp);qsort(g->cs,g->nc,sizeof(int),ricmp);}qsort(gs,ng,sizeof(LG),lgcmp);for(int i=0;i<ng;i++){LG *g=&gs[i];int r=lcount(a,g,enum_end);if(r<0){ret=-1;goto done;}g->done=r;if(!r){nlarge++;continue;}for(int k=0;k<g->n;k++){int j=g->ids[k];d[j]&=g->hist.t[k];if(!d[j]){ret=-1;goto done;}}}lfacts(a,risk,exact);if(lsafe(a))goto done;
 if(!nlarge){int stride=total+1,rows=ng+2;if(total<0||total>nh){ret=-1;goto done;}double *pre=malloc((size_t)rows*stride*sizeof(double)),*post=malloc((size_t)rows*stride*sizeof(double)),*f=malloc(stride*sizeof(double)),*o=malloc(stride*sizeof(double));if(!pre||!post||!f||!o){free(pre);free(post);free(f);free(o);ret=0;goto done;}for(int i=0;i<rows*stride;i++)pre[i]=post[i]=-INFINITY;pre[0]=post[(rows-1)*stride]=0;int K=0,free_unknown=0;for(int k=0;k<nf;k++)if(d[fr[k]]&1)free_unknown++;else K++;for(int i=0;i<=ng;i++){int max=i==ng?nf:gs[i].n;for(int k=0;k<=total;k++){f[k]=-INFINITY;if(i==ng){if(k>=K&&k<=K+free_unknown)f[k]=lgamma(free_unknown+1)-lgamma(k-K+1)-lgamma(free_unknown-k+K+1)+k*log(4.);}else if(k<=max&&gs[i].hist.a[k])f[k]=log(gs[i].hist.a[k]);}lconv(pre+i*stride,f,pre+(i+1)*stride,total,MIN(max,total));}double den=pre[(rows-1)*stride+total];if(!isfinite(den)){ret=-1;free(pre);free(post);free(f);free(o);goto done;}for(int i=ng;i>=0;i--){int max=i==ng?nf:gs[i].n;for(int k=0;k<=total;k++){f[k]=-INFINITY;if(i==ng){if(k>=K&&k<=K+free_unknown)f[k]=lgamma(free_unknown+1)-lgamma(k-K+1)-lgamma(free_unknown-k+K+1)+k*log(4.);}else if(k<=max&&gs[i].hist.a[k])f[k]=log(gs[i].hist.a[k]);}lconv(post+(i+1)*stride,f,post+i*stride,total,MIN(max,total));}for(int i=0;i<=ng;i++){int max=i==ng?nf:gs[i].n,len=i==ng?nf:gs[i].n;lconv(pre+i*stride,post+(i+1)*stride,o,total,total);for(int k=0;k<len;k++){int j=i==ng?fr[k]:gs[i].ids[k];if(exact[j])continue;double yes=-INFINITY,no=-INFINITY;for(int x=0;x<=max&&x<=total;x++){double other=o[total-x];if(!isfinite(other))continue;if(i==ng){if(x<K||x>K+free_unknown||!free_unknown)continue;double z=lgamma(free_unknown+1)-lgamma(x-K+1)-lgamma(free_unknown-x+K+1)+x*log(4.);if(x>K)yes=logadd(yes,other+z+log((double)(x-K)/free_unknown));if(x<K+free_unknown)no=logadd(no,other+z+log((double)(free_unknown-x+K)/free_unknown));}else{uint32_t all=gs[i].hist.a[x],y=gs[i].hist.b[k][x];if(y)yes=logadd(yes,other+log(y));if(all>y)no=logadd(no,other+log(all-y));}}if(!isfinite(yes))d[j]&=1;else if(!isfinite(no))d[j]&=30;double p=!isfinite(yes)?0:!isfinite(no)?1:fmax(1e-12,fmin(1-1e-12,floor(exp(yes-den)*1e12+1e-6)/1e12));risk[j]=p;exact[j]=1;}}free(pre);free(post);free(f);free(o);ret=2;goto done;}
 fs=calloc(a->nc,sizeof(BF));adj=calloc(a->n,sizeof(BA));if(!fs||!adj){ret=0;goto done;}int nfac=0,fixed=0,un=0;for(int j=0;j<a->n;j++)if(b[j]==COVERED){fixed+=!(d[j]&1);un+=(d[j]&1)&&d[j]>1;}double rho=fmax(.01,fmin(.99,(double)(total-fixed)/fmax(1,un))),lambda=rho/(1-rho);for(int i=0;i<ng;i++)if(!gs[i].done)for(int k=0;k<gs[i].nc;k++){Clue *c=&a->c[gs[i].cs[k]];BF *f=&fs[nfac];f->n=c->n;f->clue=c->clue;f->first=c->id;f->second=-2;memcpy(f->vs,c->v,c->n*sizeof(int));message_load(a,f);for(int j=0;j<f->n;j++){BA *l=&adj[f->vs[j]];l->f[l->n]=nfac;l->k[l->n++]=j;}nfac++;}lestimate(a,gs,ng,fr,nf,fs,adj,lambda,risk,exact);for(int pass=0;pass<12&&nowms()<end-12;pass++){double delta=0;int complete=1;for(int i=0;i<nfac;i++){if(nowms()>end-10){complete=0;break;}BF *f=&fs[i];double in[9][5]={{0}},out[9][5]={{0}};for(int k=0;k<f->n;k++)lbelief(fs,adj,d,lambda,f->vs[k],i,in[k]);if(!single_out(f,mode,in,out))continue;for(int k=0;k<f->n;k++){lnorm(out[k],d[f->vs[k]]);for(int t=0;t<5;t++){double v=.55*out[k][t]+.45*f->msg[k][t];delta=fmax(delta,fabs(v-f->msg[k][t]));f->msg[k][t]=v;}}}double mean=lestimate(a,gs,ng,fr,nf,fs,adj,lambda,risk,exact),err=total-mean;if(!complete)break;lambda=fmax(1e-6,fmin(1e6,lambda*exp(fmax(-.7,fmin(.7,err/fmax(1,nh*.18))))));if(delta<.002&&fabs(err)<.3)break;}for(int i=0;i<nfac;i++)message_save(a,&fs[i]);int target=total;for(int j=0;j<a->n;j++)if(b[j]==COVERED){if(exact[j])target-=risk[j]==1;else{double p=risk[j];risk[j]=1/(1+exp(log((1-p)/p)/1.7));}}/* The odds are invariant across the bisection. Preserve row order. */
 int odds_n=0,odds_id[N];double odds[N];for(int j=0;j<a->n;j++)if(b[j]==COVERED&&!exact[j]){odds_id[odds_n]=j;odds[odds_n++]=log((1-risk[j])/risk[j]);}double lo=-30,hi=30;for(int k=0;k<45;k++){double mid=(lo+hi)/2,s=0;for(int j=0;j<odds_n;j++)s+=1/(1+exp(odds[j]-mid));if(s<target)lo=mid;else hi=mid;}for(int j=0;j<odds_n;j++)risk[odds_id[j]]=fmax(1e-9,fmin(1-1e-9,1/(1+exp(odds[j]-(lo+hi)/2))));
 // Reference focused local proof: the five lowest-risk candidates; 7 clues, 12 variables.
 {int rank[N],nr=0;for(int j=0;j<a->n;j++)if(b[j]==COVERED&&!exact[j]&&a->adj[j].n)rank[nr++]=j;for(int i=1;i<nr;i++){int j=rank[i],k=i;while(k&&risk[rank[k-1]]>risk[j]){rank[k]=rank[k-1];k--;}rank[k]=j;}double until=MIN(end,nowms()+120);for(int k=0;k<nr&&k<5&&nowms()<until;k++){int j=rank[k],todo[N*8],head=0,tail=0;uint8_t visited[N]={0};LG g={.n=1,.ids={j}};Adj ad=a->adj[j];for(int v=0;v<ad.n;v++)todo[tail++]=ad.c[v];while(head<tail&&g.nc<7){int ci=todo[head++];if(visited[ci])continue;visited[ci]=1;Clue *c=&a->c[ci];int extra=0;for(int v=0;v<c->n;v++)extra+=pos(g.ids,g.n,c->v[v])<0;if(g.n+extra>12)continue;g.cs[g.nc++]=ci;for(int v=0;v<c->n;v++){int u=c->v[v];if(pos(g.ids,g.n,u)<0)g.ids[g.n++]=u;Adj z=a->adj[u];for(int t=0;t<z.n;t++)if(!visited[z.c[t]]&&tail<N*8)todo[tail++]=z.c[t];}}if(!g.nc)continue;uint8_t ds[N];memcpy(ds,d,a->n);ds[j]&=30;int nodes=0;int x=lwalk(a,&g,ds,NULL,MIN(until,nowms()+24),&nodes,3500,1);if(x==0){d[j]=1;risk[j]=0;exact[j]=1;}}}
 done:free(gs);free(fs);free(adj);free(a);return ret;}
/* accurateRisk's bounded extended local proof and globalProof's incremental
 * failed literal propagation. All three outcomes are distinct: contradiction,
 * surviving assignment, and timeout. Only contradiction narrows a domain. */
static int extra_vars(Clue *c,LG *g){int n=0;for(int k=0;k<c->n;k++)n+=pos(g->ids,g->n,c->v[k])<0;return n;}
static int ep_sat(Board *a,LG *g,uint8_t *d,const int *cap,const int *outside_min,const int *outside_max,double until,int *nodes){if(++*nodes>10000||nowms()>until)return -1;int changed=1;while(changed){if(nowms()>until)return -1;changed=0;for(int k=0;k<g->nc;k++){Clue *c=&a->c[g->cs[k]];uint8_t s[8];if(!lsupport(a,c,d,s))return 0;for(int j=0;j<c->n;j++){int v=c->v[j],m=d[v]&s[j];if(!m)return 0;if(m!=d[v]){d[v]=m;changed=1;}}}if(cap)for(int t=0;t<5;t++){int lo=outside_min[t],hi=outside_max[t],bit=1<<t;for(int k=0;k<g->n;k++){int m=d[g->ids[k]];lo+=m==bit;hi+=!!(m&bit);}if(cap[t]<lo||cap[t]>hi)return 0;for(int k=0;k<g->n;k++){int v=g->ids[k],m=d[v];if(cap[t]==lo&&m!=bit)m&=~bit;if(cap[t]==hi&&(m&bit))m=bit;if(!m)return 0;if(m!=d[v]){d[v]=m;changed=1;}}}}
 int v=-1,best=10000;for(int i=0;i<g->n;i++){int j=g->ids[i];if(pc(d[j])>1){int s=pc(d[j])*10-a->adj[j].n;if(s<best){best=s;v=j;}}}if(v<0)return 1;for(int t=0;t<5;t++)if(d[v]&(1<<t)){uint8_t q[N];memcpy(q,d,a->n);q[v]=1<<t;int r=ep_sat(a,g,q,cap,outside_min,outside_max,until,nodes);if(r!=0)return r;}return 0;}
int cw_extended_local_proof(int w,int h,int mode,const int16_t *b,uint8_t *d,const int32_t *counts,const double *risk,int ms){if(ms<=0)return 0;Board *a=makeboard(w,h,mode,b,d);if(!a)return 0;int rank[N],nr=0,nh=0,cap[5],found=0;for(int j=0;j<a->n;j++)if(b[j]==COVERED){nh++;if((d[j]&1)&&(d[j]&30)&&a->adj[j].n)rank[nr++]=j;}cap[0]=nh;if(counts)for(int t=1;t<5;t++){cap[t]=counts[t-1];cap[0]-=cap[t];}for(int i=1;i<nr;i++){int j=rank[i],k=i;while(k&&risk[rank[k-1]]>risk[j]){rank[k]=rank[k-1];k--;}rank[k]=j;}double end=nowms()+ms;for(int k=0;k<nr&&k<18&&nowms()<end;k++){int j=rank[k];LG g={.n=1,.ids={j}};int todo[N*8],nt=0;uint8_t visited[N]={0};Adj ad=a->adj[j];for(int i=0;i<ad.n;i++)todo[nt++]=ad.c[i];while(nt&&g.nc<16){int ix=0,score=10000,raw=0;for(int q=0;q<nt;q++){Clue *c=&a->c[todo[q]];int s=extra_vars(c,&g);if(s<score||(s==score&&c->raw<raw)){score=s;raw=c->raw;ix=q;}}int ci=todo[ix];memmove(todo+ix,todo+ix+1,(--nt-ix)*sizeof(int));if(visited[ci])continue;visited[ci]=1;Clue *c=&a->c[ci];if(g.n+extra_vars(c,&g)>23)continue;g.cs[g.nc++]=ci;for(int v=0;v<c->n;v++){int u=c->v[v];if(pos(g.ids,g.n,u)<0)g.ids[g.n++]=u;Adj z=a->adj[u];for(int t=0;t<z.n;t++)if(!visited[z.c[t]]&&nt<N*8)todo[nt++]=z.c[t];}}if(!g.nc)continue;int lo[5]={0},hi[5]={0};if(counts)for(int v=0;v<a->n;v++)if(b[v]==COVERED&&pos(g.ids,g.n,v)<0)for(int t=0;t<5;t++){lo[t]+=d[v]==(1<<t);hi[t]+=!!(d[v]&(1<<t));}uint8_t ds[N];memcpy(ds,d,a->n);ds[j]&=30;int nodes=0;if(ep_sat(a,&g,ds,counts?cap:NULL,lo,hi,MIN(end,nowms()+55),&nodes)==0){d[j]=1;found++;}}free(a);return found;}
static void gp_push(Board *a,int v,int *todo,int *nt,uint8_t *queued){Adj ad=a->adj[v];for(int k=0;k<ad.n;k++){int c=ad.c[k];if(!queued[c]){queued[c]=1;todo[(*nt)++]=c;}}}
static int gp_prop(Board *a,uint8_t *d,int changed,const int *cap,int total,double end,int *steps){int todo[N],nt=0,dirty=1;uint8_t queued[N]={0};gp_push(a,changed,todo,&nt,queued);while(nt||dirty){if(nowms()>=end||*steps>160000)return -1;while(nt){int k=todo[--nt];queued[k]=0;(*steps)++;if(((*steps)&63)==0&&(nowms()>=end||*steps>160000))return -1;Clue *c=&a->c[k];uint8_t su[8];if(!lsupport(a,c,d,su))return 0;for(int i=0;i<c->n;i++){int v=c->v[i],m=d[v]&su[i];if(!m)return 0;if(m!=d[v]){d[v]=m;gp_push(a,v,todo,&nt,queued);dirty=1;}}}if(dirty){dirty=0;static const int sets[]={1,2,4,8,16,30,3,5,9,17,6,10,18,12,20,24};for(int k=0;k<(cap?16:1);k++){int s=cap?sets[k]:30,want=total,lo=0,hi=0;if(cap){want=0;for(int t=0;t<5;t++)if(s&(1<<t))want+=cap[t];}for(int v=0;v<a->n;v++)if(a->b[v]==COVERED){lo+=!(d[v]&~s);hi+=!!(d[v]&s);}if(want<lo||want>hi)return 0;if(want==lo||want==hi)for(int v=0;v<a->n;v++)if(a->b[v]==COVERED){int m=d[v];if(want==lo&&(m&~s))m&=~s;if(want==hi&&(m&s))m&=s;if(!m)return 0;if(m!=d[v]){d[v]=m;gp_push(a,v,todo,&nt,queued);dirty=1;}}}}}return 1;}
static int gp_branch(Board *a,uint8_t *ds,int changed,int depth,int root,const int *cap,int total,double end,int *steps){int r=gp_prop(a,ds,changed,cap,total,end,steps);if(r!=1)return r;if(!depth||nowms()>=end)return 1;int v=-1;double best=1e30;for(int j=0;j<a->n;j++)if(a->b[j]==COVERED&&pc(ds[j])>1&&a->adj[j].n){double dist=abs(j%a->w-root%a->w)+abs(j/a->w-root/a->w),q=pc(ds[j])*10+dist*1.2-a->adj[j].n*1.2-(ds[j]!=a->d[j]?5:0);if(q<best){best=q;v=j;}}if(v<0)return 1;int masks[5],n=0;if((ds[v]&1)&&(ds[v]&30)){masks[n++]=1;masks[n++]=ds[v]&30;}else for(int t=0;t<5;t++)if(ds[v]&(1<<t))masks[n++]=1<<t;for(int k=0;k<n;k++){uint8_t q[N];memcpy(q,ds,a->n);q[v]=masks[k];r=gp_branch(a,q,v,depth-1,root,cap,total,end,steps);if(r!=0)return r;}return 0;}
int cw_global_proof(int w,int h,int mode,const int16_t *b,uint8_t *d,int total,const int32_t *counts,const double *risk,int ms){if(ms<=0)return 0;Board *a=makeboard(w,h,mode,b,d);if(!a)return 0;int rank[N],nr=0,nh=0,cap[5],steps=0,found=0;for(int j=0;j<a->n;j++)if(b[j]==COVERED){nh++;if((d[j]&1)&&(d[j]&30)&&a->adj[j].n)rank[nr++]=j;}cap[0]=nh-total;if(counts)for(int t=1;t<5;t++)cap[t]=counts[t-1];for(int i=1;i<nr;i++){int j=rank[i],k=i;while(k&&(risk[rank[k-1]]>risk[j]||(risk[rank[k-1]]==risk[j]&&a->adj[rank[k-1]].n<a->adj[j].n))){rank[k]=rank[k-1];k--;}rank[k]=j;}double end=nowms()+ms;int depths[]={0,2,4},limits[]={140,45,20},times[]={40,70,130};for(int k=0;k<3;k++){for(int i=0;i<nr&&i<limits[k]&&nowms()<end&&steps<=160000;i++){int j=rank[i];if(!(d[j]&1)||!(d[j]&30))continue;uint8_t ds[N];memcpy(ds,d,a->n);ds[j]&=30;int r=gp_branch(a,ds,j,depths[k],j,counts?cap:NULL,total,MIN(end,nowms()+times[k]),&steps);if(r==0){d[j]=1;found++;r=gp_prop(a,d,j,counts?cap:NULL,total,end,&steps);if(r==0){free(a);return -1;}if(r<0)break;}}if(found||nowms()>=end||steps>160000)break;}free(a);return found;}
/* Reference pipeline. The public board is the only input; all stages operate
 * on the same domains. This is called by Zig and by the offline C test driver. */
extern int cw_typed_stage(int,int,int,const int16_t*,uint8_t*,const int32_t*,double*,uint8_t*,int,int);
static int ref_safe(const int16_t *b,const uint8_t *d,int n){for(int i=0;i<n;i++)if(b[i]==COVERED&&d[i]==1)return 1;return 0;}
static int ref_all(const int16_t *b,const uint8_t *exact,int n){for(int i=0;i<n;i++)if(b[i]==COVERED&&!exact[i])return 0;return 1;}
static void ref_facts(const int16_t *b,const uint8_t *d,int n,double *risk,uint8_t *exact){for(int j=0;j<n;j++)if(b[j]==COVERED){if(d[j]==1){risk[j]=0;exact[j]=1;}else if(!(d[j]&1)){risk[j]=1;exact[j]=1;}}}
static int ref_propagate(int w,int h,int mode,const int16_t *b,uint8_t *d,int total,const int32_t *counts,double end){int n=w*h,nh=0,cap[5]={0};for(int j=0;j<n;j++){if(b[j]==COVERED){nh++;if(!d[j])return 0;}else if(b[j]==-100){for(int y=j/w-1;y<=j/w+1;y++)for(int x=j%w-1;x<=j%w+1;x++){if(x<0||x>=w||y<0||y>=h)continue;int v=y*w+x;if(b[v]==COVERED){d[v]&=1;if(!d[v])return 0;}}}}if(total<0||total>nh)return 0;cap[0]=nh-total;if(counts)for(int t=1;t<5;t++)cap[t]=counts[t-1];Board *a=makeboard(w,h,mode,b,d);if(!a)return -1;
 // A numeric clue (even zero) requires a nonzero neighbor. Empty cells
 // are a different sprite and were propagated above.
 for(int j=0;j<n;j++)if(b[j]>=-64&&b[j]<=64){int k=0;for(int y=j/w-1;y<=j/w+1;y++)for(int x=j%w-1;x<=j%w+1;x++){if(x<0||x>=w||y<0||y>=h)continue;int v=y*w+x;if(b[v]==COVERED&&d[v]>1)k++;}if(!k){free(a);return 0;}}
 int change=1,ret=1;while(change&&nowms()<end){change=0;for(int i=0;i<a->nc;i++){Clue *c=&a->c[i];uint8_t s[8];if(!lsupport(a,c,d,s)){ret=0;goto done;}for(int k=0;k<c->n;k++){int j=c->v[k],m=d[j]&s[k];if(!m){ret=0;goto done;}if(m!=d[j]){d[j]=m;change=1;}}}for(int si=1;si<=30;si++){if(!counts&&si!=30)continue;int want=total,lo=0,hi=0;if(counts){want=0;for(int t=0;t<5;t++)if(si&(1<<t))want+=cap[t];}for(int j=0;j<n;j++)if(b[j]==COVERED){lo+=!(d[j]&~si);hi+=!!(d[j]&si);}if(want<lo||want>hi){ret=0;goto done;}if(want==lo||want==hi)for(int j=0;j<n;j++)if(b[j]==COVERED){int m=d[j];if(want==lo&&(m&~si))m&=~si;if(want==hi&&(m&si))m&=si;if(!m){ret=0;goto done;}if(m!=d[j]){d[j]=m;change=1;}}}}
 done:free(a);return ret;}
static void ref_calibrate(const int16_t *b,int n,int total,double *risk,const uint8_t *exact){int goal=total,uncertain=0,ids[N];double odds[N];for(int j=0;j<n;j++)if(b[j]==COVERED){if(exact[j])goal-=risk[j]==1;else if(isfinite(risk[j]))ids[uncertain++]=j;}if(goal<=0||goal>=uncertain)return;for(int j=0;j<uncertain;j++){double p=fmax(1e-8,fmin(1-1e-8,risk[ids[j]]));odds[j]=log((1-p)/p);}double lo=-25,hi=25;for(int it=0;it<32;it++){double m=(lo+hi)/2,s=0;for(int j=0;j<uncertain;j++)s+=1/(1+exp(odds[j]-m));if(s<goal)lo=m;else hi=m;}for(int j=0;j<uncertain;j++)risk[ids[j]]=1/(1+exp(odds[j]-(lo+hi)/2));}
static void ref_exact_scores(int n,const int16_t *b,uint8_t *d,double *risk,uint8_t *exact,double *types,uint8_t *av){for(int j=0;j<n;j++)if(b[j]==COVERED){double p=1-types[5*j];risk[j]=d[j]==1?0:!(d[j]&1)?1:fmax(1e-12,fmin(1-1e-12,floor(p*1e12+1e-5)/1e12));exact[j]=1;av[j]=1;for(int t=0;t<5;t++){double v=types[j*5+t];types[j*5+t]=floor(v*1e12+1e-5)/1e12;}}}
/* Stats: stage, typed-exact, pair joins, local count cache hits, local cutoff
 * cache hits, BP sweeps, VE refined, extended proofs, separator solved,
 * separator cache hits, global proofs, type refined. */
/* Optional per-stage diagnostics. No clock reads when disabled. The
 * production solver's arguments, deadlines and return values are unchanged. */
#define CW_STAGE_N 11
static int cw_stage_on;
static double cw_stage_started, cw_stage_ms[CW_STAGE_N];
static uint32_t cw_stage_calls[CW_STAGE_N];
void cw_profile_stage_start(int on){
    cw_stage_on=on;
    if(on){memset(cw_stage_ms,0,sizeof(cw_stage_ms));memset(cw_stage_calls,0,sizeof(cw_stage_calls));}
}
void cw_profile_stage_read(double *ms,uint32_t *calls){
    memcpy(ms,cw_stage_ms,sizeof(cw_stage_ms));memcpy(calls,cw_stage_calls,sizeof(cw_stage_calls));
}
static void cw_stage_begin(void){if(cw_stage_on)cw_stage_started=nowms();}
static int cw_stage_end(int id,int result){
    if(cw_stage_on){cw_stage_ms[id]+=nowms()-cw_stage_started;cw_stage_calls[id]++;}
    return result;
}
#define CW_STAGE(id,expr) (cw_stage_begin(),cw_stage_end((id),(expr)))
int cw_reference_solve(int w,int h,int mode,const int16_t *b,uint8_t *d,const int32_t *counts,double *risk,uint8_t *exact,double *types,uint8_t *av,int ms,int *stats){int n=w*h;if(w<1||w>40||h<1||h>30||!counts)return 0;double start=nowms();memset(stats,0,12*sizeof(int));memset(exact,0,n);memset(av,0,n);memset(types,0,5*n*sizeof(double));int total=0;for(int t=0;t<4;t++){if(counts[t]<0)return -1;total+=counts[t];}for(int j=0;j<n;j++)risk[j]=NAN;
 if(CW_STAGE(0,ref_propagate(w,h,mode,b,d,total,NULL,start+ms))<=0)return -1;if(CW_STAGE(0,ref_propagate(w,h,mode,b,d,total,counts,nowms()+80))<=0)return -1;ref_facts(b,d,n,risk,exact);stats[0]=1;
 if(ref_safe(b,d,n))goto finish;
 {double localstart=nowms();int localms=(int)fmax(200,fmin(350,ms*.22));int r=CW_STAGE(1,cw_pair_proof(w,h,mode,b,d,(int)fmax(45,fmin(220,localms*.22))));if(r<0)return -1;stats[2]=r;if(CW_STAGE(0,ref_propagate(w,h,mode,b,d,total,NULL,localstart+localms))<=0)return -1;ref_facts(b,d,n,risk,exact);stats[0]=2;if(ref_safe(b,d,n))goto finish;
  uint64_t a=l_hits,c=l_hard;r=CW_STAGE(2,cw_local_infer(w,h,mode,b,d,total,risk,exact,(int)fmax(1,localms-(nowms()-localstart))));stats[3]=(int)(l_hits-a);stats[4]=(int)(l_hard-c);if(r<0)return -1;stats[0]=3;if(CW_STAGE(0,ref_propagate(w,h,mode,b,d,total,counts,nowms()+80))<=0)return -1;ref_facts(b,d,n,risk,exact);if(ref_safe(b,d,n))goto finish;}
 {uint8_t quality[N]={0};double deadline=MIN(start+ms-150,nowms()+fmin(1800,ms*.30));int r=CW_STAGE(3,cw_typed_stage(w,h,mode,b,d,counts,types,quality,(int)(deadline-nowms()),0));if(r<0)return -1;if(r==2){stats[0]=4;stats[1]=1;ref_exact_scores(n,b,d,risk,exact,types,av);goto finish;}}
 {double accstart=nowms(),accms=fmax(250,fmin(2500,ms*.50)-(accstart-start)),accend=accstart+fmax(200,accms),weights[5]={0};for(int j=0;j<n;j++)if(b[j]==COVERED&&risk[j]!=0&&risk[j]!=1)exact[j]=0;uint8_t quality[N]={0};int r=CW_STAGE(4,cw_typed_stage(w,h,mode,b,d,counts,types,quality,(int)fmax(120,accms*.35),1));if(r<0)return -1;if(r==2){stats[0]=4;stats[1]=1;ref_exact_scores(n,b,d,risk,exact,types,av);goto finish;}stats[0]=5;
  r=CW_STAGE(5,cw_cluster_bp(w,h,mode,b,d,counts,risk,weights,(int)fmax(0,accend-nowms())));if(r<0)return -1;stats[5]=r;ref_facts(b,d,n,risk,exact);if(ref_safe(b,d,n))goto finish;int remaining=(int)(MIN(accend-35,accstart+fmax(200,accms*.87))-nowms());if(remaining>0){r=CW_STAGE(6,cw_risk_refine(w,h,mode,b,d,risk,weights,remaining));if(r<0)return -1;stats[6]=r;ref_facts(b,d,n,risk,exact);if(ref_safe(b,d,n))goto finish;}
  ref_calibrate(b,n,total,risk,exact);stats[7]=CW_STAGE(7,cw_extended_local_proof(w,h,mode,b,d,counts,risk,(int)(accend-nowms())));ref_facts(b,d,n,risk,exact);if(ref_safe(b,d,n))goto finish;}
 if(!ref_all(b,exact,n)){int remaining=(int)(MIN(start+ms-1550,nowms()+1200)-nowms());uint64_t h0=rhits;int r=CW_STAGE(8,cw_region_enhance(w,h,mode,b,d,counts,risk,types,av,remaining));if(r<0)return -1;stats[8]=r;stats[9]=(int)(rhits-h0);if(r)stats[0]=6;ref_facts(b,d,n,risk,exact);if(ref_safe(b,d,n))goto finish;}
 if(!ref_all(b,exact,n)){int remaining=(int)(MIN(start+ms-200,nowms()+1400)-nowms());int r=CW_STAGE(9,cw_global_proof(w,h,mode,b,d,total,counts,risk,remaining));if(r<0)return -1;stats[10]=r;if(r)stats[0]=7;}
 finish:if(CW_STAGE(0,ref_propagate(w,h,mode,b,d,total,counts,nowms()+80))<=0)return -1;ref_facts(b,d,n,risk,exact);if(!stats[1]){int r=CW_STAGE(10,cw_type_refine(w,h,mode,b,d,counts,types,av,(int)fmin(450,fmax(100,ms*.18))));if(r<0)return -1;stats[11]=r;if(CW_STAGE(0,ref_propagate(w,h,mode,b,d,total,counts,nowms()+80))<=0)return -1;ref_facts(b,d,n,risk,exact);}return 1;}
