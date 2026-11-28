/* Exact frontier/component counting for the Zig solver. Public clue data only.
 * All cutoff results are discarded; no sampled/weighted 0 or 1 becomes proof. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#define N 1200
#define S (17*17*2)
#define F 1200
#define V 64
#define MIN(a,b) ((a)<(b)?(a):(b))
#define MAX(a,b) ((a)>(b)?(a):(b))
static const int DX[5]={0,1,-1,0,0},DY[5]={0,0,0,1,-1};
static int pop(int m){int n=0;for(;m;m&=m-1)n++;return n;}
static int one(int m){for(int t=0;t<5;t++)if(m==(1<<t))return t;return -1;}
static int idx(int x,int y,int used){return ((x+8)*17+y+8)*2+used;}
static int allowed(int mode,int clue,int x,int y,int used){return clue==-100?!used:used&&x*x+(mode?-1:1)*y*y==clue;}
typedef struct {int clue,n,vs[8],bx,by,used;} Factor;
typedef struct {int n,ids[8];} Links;
typedef struct {int n,ids[V],factor_count,fac_ids[F];int lower[5],upper[5],used[5];int exact,free_n;int free_ids[N];} Group;
typedef struct {int n,vars[8],base_x,base_y,base_used,px,py,pu,pos; unsigned char ok[9][S];} WorkFactor;
typedef struct {int n,ids[8];} WLinks;
typedef struct {int mode,w,h,n,nf;const int16_t *clues;const uint8_t *masks;int has_counts,cap[5],fixed[5];Factor fac[F];Links links[N];int hidden[N];} Board;
typedef struct {uint32_t key,count,nums[24][5];} HBin;
typedef struct {int n,ids[24],nb,capacity,refs,cached;HBin *bins;int *map;} Hist;
typedef struct {const Board *b;Group *g;Hist *hist;double deadline;WorkFactor *fac;WLinks links[V];int assignment[V];uint8_t support[V],free_support;double sums[V][5],free_sums[5],den,maxlog;double prior[5],logfact[N+1];uint64_t nodes,limit;int cutoff;uint64_t leaves;} Work;
static void prepare(Board *b){
 for(int i=0;i<b->n;i++){if(b->clues[i]==-101){b->hidden[i]=1;int t=one(b->masks[i]);if(t>=0)b->fixed[t]++;continue;}if(b->clues[i]==-102)continue;Factor f={.clue=b->clues[i]};
  for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){if(!dx&&!dy)continue;int x=i%b->w+dx,y=i/b->w+dy;if(x<0||y<0||x>=b->w||y>=b->h)continue;int j=y*b->w+x;if(b->clues[j]!=-101)continue;int t=one(b->masks[j]);if(t<0)f.vs[f.n++]=j;else {f.bx+=DX[t];f.by+=DY[t];f.used|=t!=0;}}
  if(!f.n)continue;int k=b->nf++;b->fac[k]=f;for(int j=0;j<f.n;j++){Links *l=&b->links[f.vs[j]];l->ids[l->n++]=k;}
 }
}
static void set_bounds(const Board *b,Group *g){
 int inside[N]={0};for(int i=0;i<g->n;i++)inside[g->ids[i]]=1;
 for(int i=0;i<g->free_n;i++)inside[g->free_ids[i]]=1;
 for(int t=0;t<5;t++){
  int outmax=0,outmin=0;for(int j=0;j<b->n;j++)if(b->hidden[j]&&!inside[j]&&one(b->masks[j])<0){outmax+=(b->masks[j]>>t)&1;outmin+=b->masks[j]==(1<<t);}
  g->lower[t]=b->has_counts?MAX(0,b->cap[t]-b->fixed[t]-outmax):0;g->upper[t]=b->has_counts?b->cap[t]-b->fixed[t]-outmin:g->n+g->free_n;
 }
}
static int weight_order(const Board *b,int i){return pop(b->masks[i])*64-b->links[i].n;}
static int group_prepare(Work *w){
 Group *g=w->g;const Board *b=w->b;
 for(int i=1;i<g->n;i++){int a=g->ids[i],k=i;while(k&&weight_order(b,g->ids[k-1])>weight_order(b,a)){g->ids[k]=g->ids[k-1];k--;}g->ids[k]=a;}
 int index[N];for(int j=0;j<N;j++)index[j]=-1;for(int i=0;i<g->n;i++)index[g->ids[i]]=i;
 w->fac=calloc((size_t)MAX(g->factor_count,1),sizeof(WorkFactor));if(!w->fac)return 0;
 for(int k=0;k<g->factor_count;k++){
  Factor f=b->fac[g->fac_ids[k]];WorkFactor *p=&w->fac[k];p->n=f.n;p->base_x=p->px=f.bx;p->base_y=p->py=f.by;p->base_used=p->pu=f.used;
  for(int j=0;j<f.n;j++){int i=index[f.vs[j]];if(i<0)return 0;p->vars[j]=i;}
  for(int i=1;i<p->n;i++){int a=p->vars[i],j=i;while(j&&p->vars[j-1]>a){p->vars[j]=p->vars[j-1];j--;}p->vars[j]=a;}
  for(int j=0;j<p->n;j++){WLinks *l=&w->links[p->vars[j]];l->ids[l->n++]=k;}
  for(int x=-8;x<=8;x++)for(int y=-8;y<=8;y++)for(int u=0;u<2;u++)p->ok[p->n][idx(x,y,u)]=(unsigned char)allowed(b->mode,f.clue,x,y,u);
  for(int j=p->n-1;j>=0;j--){int mask=b->masks[g->ids[p->vars[j]]];for(int x=-8;x<=8;x++)for(int y=-8;y<=8;y++)for(int u=0;u<2;u++){
    for(int t=0;t<5;t++)if(mask&(1<<t)){int nx=x+DX[t],ny=y+DY[t];if(nx< -8||nx>8||ny< -8||ny>8)continue;if(p->ok[j+1][idx(nx,ny,u|(t!=0))]){p->ok[j][idx(x,y,u)]=1;break;}}
   }}
  if(!p->ok[0][idx(p->px,p->py,p->pu)])return -1;
 }
 return 1;
}
static void hist_record(Work *w);
static double count_ms(void);
static void record(Work *w,double log_weight){
 if(w->hist){hist_record(w);return;}
 Group *g=w->g;int rem[5]={0};if(g->exact&&w->b->has_counts){int sum=0;for(int t=0;t<5;t++){rem[t]=g->upper[t]-g->used[t];if(rem[t]<0||rem[t]>g->free_n)return;sum+=rem[t];}if(sum!=g->free_n)return;
  // All free cells have the same full domain. Their multinomial completion
  // count supplies the exact global weight, not an independence estimate.
  for(int t=0;t<5;t++)log_weight-=w->logfact[rem[t]];
 }else{for(int t=0;t<5;t++)if(g->used[t]<g->lower[t])return;}
 w->leaves++;for(int i=0;i<g->n;i++)w->support[i]|=1<<w->assignment[i];for(int t=0;t<5;t++)if(rem[t]>0)w->free_support|=1<<t;
 if(log_weight>w->maxlog){double mul=w->leaves==1?0:exp(w->maxlog-log_weight);w->den*=mul;for(int i=0;i<g->n;i++)for(int t=0;t<5;t++)w->sums[i][t]*=mul;for(int t=0;t<5;t++)w->free_sums[t]*=mul;w->maxlog=log_weight;}
 double z=exp(log_weight-w->maxlog);w->den+=z;for(int i=0;i<g->n;i++)w->sums[i][w->assignment[i]]+=z;if(g->free_n)for(int t=0;t<5;t++)w->free_sums[t]+=z*rem[t]/g->free_n;
}
static void visit(Work *w,int i,double log_weight){
 if(w->cutoff)return;if(++w->nodes>w->limit||(w->deadline>0&&(w->nodes&255)==0&&count_ms()>w->deadline)){w->cutoff=1;return;}Group *g=w->g;const Board *b=w->b;
 if(i==g->n){record(w,log_weight);return;}
 int mask=b->masks[g->ids[i]];WLinks l=w->links[i];
 for(int t=0;t<5;t++)if(mask&(1<<t)){
  if(g->used[t]>=g->upper[t])continue;g->used[t]++;int ok=1,old[8];
  for(int k=0;k<l.n;k++){WorkFactor *p=&w->fac[l.ids[k]];old[k]=p->pu;p->px+=DX[t];p->py+=DY[t];p->pu|=t!=0;p->pos++;if(!p->ok[p->pos][idx(p->px,p->py,p->pu)])ok=0;}
  if(ok){int left=g->n-i-1+g->free_n;for(int k=0;k<5;k++)if(g->used[k]+left<g->lower[k])ok=0;}
  if(ok){w->assignment[i]=t;visit(w,i+1,log_weight+(g->exact&&b->has_counts?0:w->prior[t]));}
  for(int k=0;k<l.n;k++){WorkFactor *p=&w->fac[l.ids[k]];p->px-=DX[t];p->py-=DY[t];p->pu=old[k];p->pos--;}
  g->used[t]--;if(w->cutoff)return;
 }
}
/* Bounded component cache. Keys contain the complete component constraints,
 * current domains and external type bounds, not just a hash. Approximate
 * weights are reused only for identical priors; failed searches do not depend
 * on priors and are skipped only when the new node cap is no larger. */
#define CACHE_N 128
#define KEY_N 4096
typedef struct {
 uint64_t hash,age,limit; int nk,ret; int key[KEY_N]; double prior[5];
 uint8_t support[V],free_support; double scores[V][5],free_scores[5];
} CachedGroup;
static CachedGroup cache[CACHE_N]; static uint64_t cache_clock,cache_hits,cache_cutoffs,cache_nodes;
void cw_count_stats(uint64_t *out){out[0]=cache_hits;out[1]=cache_cutoffs;out[2]=cache_nodes;}
static int group_key(const Board *b,const Group *g,int *key){
 int n=0;
 #define PUT(v) do {if(n==KEY_N)return 0;key[n++]=(v);}while(0)
 PUT(b->mode);PUT(g->exact);PUT(b->has_counts);PUT(g->n);PUT(g->free_n);
 for(int t=0;t<5;t++){PUT(g->lower[t]);PUT(g->upper[t]);}
 for(int j=0;j<g->n;j++){PUT(g->ids[j]);PUT(b->masks[g->ids[j]]);}
 PUT(g->factor_count);
 for(int j=0;j<g->factor_count;j++){const Factor *f=&b->fac[g->fac_ids[j]];PUT(f->clue);PUT(f->n);PUT(f->bx);PUT(f->by);PUT(f->used);for(int k=0;k<f->n;k++)PUT(f->vs[k]);}
 #undef PUT
 return n;
}
static void replay_group(const Group *g,const CachedGroup *c,uint8_t *masks,double *scores,uint8_t *quality){
 for(int k=0;k<g->n;k++){int j=g->ids[k];masks[j]&=c->support[k];memcpy(scores+j*5,c->scores[k],5*sizeof(double));quality[j]=(uint8_t)c->ret;}
 for(int k=0;k<g->free_n;k++){int j=g->free_ids[k];masks[j]&=c->free_support;memcpy(scores+j*5,c->free_scores,5*sizeof(double));quality[j]=(uint8_t)c->ret;}
}
static int solve_group(const Board *b,Group *g,uint8_t *masks,double *scores,uint8_t *quality,uint64_t *budget,const double *prior,double deadline){
 if(g->n>V||*budget<500)return 0;set_bounds(b,g);for(int t=0;t<5;t++)if(g->upper[t]<g->lower[t])return -1;
 // Keep the enumeration order identical on cache replay.
 for(int i=1;i<g->n;i++){int a=g->ids[i],k=i;while(k&&weight_order(b,g->ids[k-1])>weight_order(b,a)){g->ids[k]=g->ids[k-1];k--;}g->ids[k]=a;}
 const uint64_t limit=MIN(*budget,g->exact?180000:60000);
 int key[KEY_N],nk=group_key(b,g,key);uint64_t hash=14695981039346656037ULL;
 for(int i=0;i<nk;i++)hash=(hash^(uint32_t)key[i])*1099511628211ULL;
 CachedGroup *slot=&cache[0];
 if(nk)for(int i=0;i<CACHE_N;i++){
  CachedGroup *c=&cache[i];if(c->age<slot->age)slot=c;
  if(!c->age||c->hash!=hash||c->nk!=nk||memcmp(c->key,key,nk*sizeof(int)))continue;
  if(c->ret==0&&c->limit>=limit){c->age=++cache_clock;cache_cutoffs++;return 0;}
  if(c->ret<0||(c->ret>0&&(g->exact||!memcmp(c->prior,prior,5*sizeof(double))))){c->age=++cache_clock;cache_hits++;if(c->ret>0)replay_group(g,c,masks,scores,quality);return c->ret;}
 }
 Work *w=calloc(1,sizeof(*w));if(!w)return 0;w->g=g;w->b=b;w->limit=limit;w->deadline=deadline;w->maxlog=-1e300;for(int t=0;t<5;t++)w->prior[t]=log(MAX(1e-8,prior[t]));for(int t=1;t<=g->free_n;t++)w->logfact[t]=w->logfact[t-1]+log((double)t);
 int prep=group_prepare(w);if(prep<=0){free(w->fac);free(w);return prep;}
 visit(w,0,0);cache_nodes+=w->nodes;*budget-=MIN(*budget,w->nodes);int ret=0;
 CachedGroup value={0};
 if(!w->cutoff){if(!w->leaves||w->den<=0)ret=-1;else{ret=g->exact?2:1;
  for(int k=0;k<g->n;k++){value.support[k]=w->support[k];for(int t=0;t<5;t++)value.scores[k][t]=w->sums[k][t]/w->den;}
  value.free_support=w->free_support;for(int t=0;t<5;t++)value.free_scores[t]=w->free_sums[t]/w->den;
  value.ret=ret;replay_group(g,&value,masks,scores,quality);
 }}
 if(nk){value.age=++cache_clock;value.hash=hash;value.limit=limit;value.nk=nk;value.ret=ret;memcpy(value.key,key,nk*sizeof(int));memcpy(value.prior,prior,5*sizeof(double));*slot=value;}
 free(w->fac);free(w);return ret;
}
/* Native typedGlobal: enumerate each component independently, accumulate a
 * four-type histogram, then combine inventories with multinomial free cells.
 * Log-space sums prevent floating-point overflow; finite support is tracked
 * separately from probability magnitude. No partial histogram proves anything. */
#define HMAX 6000
#define HMAP 16384
#define DMAP (1u<<19)
#define DMASK (DMAP-1)
#define DLIMIT 220000
#ifdef _WIN32
__declspec(dllimport) int __stdcall QueryPerformanceFrequency(int64_t*);
__declspec(dllimport) int __stdcall QueryPerformanceCounter(int64_t*);
static double count_ms(void){static int64_t f=0;int64_t v;if(!f)QueryPerformanceFrequency(&f);QueryPerformanceCounter(&v);return 1000.0*(double)v/(double)f;}
#else
static double count_ms(void){return 1000.0*(double)clock()/CLOCKS_PER_SEC;}
#endif
static uint32_t bin_key(const int *a){return (uint32_t)a[1]|((uint32_t)a[2]<<5)|((uint32_t)a[3]<<10)|((uint32_t)a[4]<<15);}
static void hist_record(Work *w){Hist *h=w->hist;uint32_t key=bin_key(w->g->used);unsigned k=(key*2654435761u)&(HMAP-1);while(h->map[k]&&h->bins[h->map[k]-1].key!=key)k=(k+1)&(HMAP-1);int i=h->map[k]-1;if(i<0){if(h->nb==HMAX){w->cutoff=1;return;}if(h->nb==h->capacity){int cap=MIN(HMAX,MAX(16,h->capacity*2));HBin *q=realloc(h->bins,(size_t)cap*sizeof(HBin));if(!q){w->cutoff=1;return;}h->bins=q;h->capacity=cap;}i=h->nb++;h->map[k]=i+1;memset(&h->bins[i],0,sizeof(HBin));h->bins[i].key=key;}HBin *b=&h->bins[i];b->count++;for(int j=0;j<h->n;j++)b->nums[j][w->assignment[j]]++;}
static void hist_free(Hist *h){if(h){free(h->bins);free(h->map);free(h);}}
/* Exact cache signature, not hash-only. Cache holds only small complete tables. */
#define HCACHE 96
static struct {Hist *h;uint64_t age,hash;int n,key[KEY_N];} hcache[HCACHE];static uint64_t hclock;
static Hist *hist_get(const Board *b,Group *g,double end,int *status){
 *status=0;for(int t=0;t<5;t++){g->lower[t]=0;g->upper[t]=g->n;g->used[t]=0;}g->exact=0;g->free_n=0;
 for(int i=1;i<g->n;i++){int a=g->ids[i],k=i;while(k&&weight_order(b,g->ids[k-1])>weight_order(b,a)){g->ids[k]=g->ids[k-1];k--;}g->ids[k]=a;}
 int key[KEY_N],nk=group_key(b,g,key);uint64_t hash=14695981039346656037ULL;for(int i=0;i<nk;i++)hash=(hash^(uint32_t)key[i])*1099511628211ULL;int slot=-1;
 for(int k=0;k<HCACHE;k++){if(hcache[k].h&&nk&&hcache[k].hash==hash&&hcache[k].n==nk&&!memcmp(hcache[k].key,key,nk*sizeof(int))){Hist *h=hcache[k].h;h->refs++;hcache[k].age=++hclock;*status=1;cache_hits++;return h;}if(!hcache[k].h||hcache[k].h->refs==0){if(slot<0||hcache[k].age<hcache[slot].age)slot=k;}}
 Hist *h=calloc(1,sizeof(Hist));Work *w=calloc(1,sizeof(Work));if(!h||!w){hist_free(h);free(w);return NULL;}h->map=calloc(HMAP,sizeof(int));if(!h->map){hist_free(h);free(w);return NULL;}h->n=g->n;h->refs=1;memcpy(h->ids,g->ids,g->n*sizeof(int));w->g=g;w->b=b;w->hist=h;w->limit=75000;w->deadline=MIN(end,count_ms()+250);int ok=group_prepare(w);if(ok>0)visit(w,0,0);cache_nodes+=w->nodes;if(ok<0||(!w->cutoff&&ok>0&&!h->nb))*status=-1;else if(ok>0&&!w->cutoff)*status=1;free(w->fac);free(w);free(h->map);h->map=NULL;
 if(*status!=1){hist_free(h);return NULL;}if(nk&&slot>=0&&h->nb*h->n<=40000){hist_free(hcache[slot].h);hcache[slot].h=h;hcache[slot].age=++hclock;hcache[slot].hash=hash;hcache[slot].n=nk;memcpy(hcache[slot].key,key,nk*sizeof(int));h->cached=1;}return h;
}
static void hist_release(Hist *h){if(h&&--h->refs==0&&!h->cached)hist_free(h);}
static double ladd(double a,double b){if(a==-INFINITY)return b;if(b==-INFINITY)return a;if(a<b){double q=a;a=b;b=q;}return a+log1p(exp(b-a));}
static uint64_t rkey(const int *a){return (uint64_t)a[0]|((uint64_t)a[1]<<11)|((uint64_t)a[2]<<22)|((uint64_t)a[3]<<33);}
static void unpack(uint64_t k,int *r){for(int t=0;t<4;t++)r[t]=(int)((k>>(t*11))&2047);}
static int subtract(uint64_t key,uint32_t bin,uint64_t *out){int a[4];unpack(key,a);for(int t=0;t<4;t++){a[t]-=(bin>>(5*t))&31;if(a[t]<0)return 0;}*out=rkey(a);return 1;}
static unsigned hash64(uint64_t k){k^=k>>33;k*=0xff51afd7ed558ccdULL;k^=k>>33;return (unsigned)k&DMASK;}
typedef struct{uint64_t key;double val;} Memo;
typedef struct{int n,free_n,aborted;unsigned steps,used;double end;Hist **hist;Memo *memo;int suffix[N+1];double logfac[N+1];} Dp;
static int dcheck(Dp *d){if(++d->steps>DLIMIT||((d->steps&255)==0&&count_ms()>d->end)){d->aborted=1;return 0;}return !d->aborted;}
static double freeways(Dp *d,uint64_t k){int r[4];unpack(k,r);int z=d->free_n-r[0]-r[1]-r[2]-r[3];if(z<0)return -INFINITY;double v=d->logfac[d->free_n]-d->logfac[z];for(int t=0;t<4;t++)v-=d->logfac[r[t]];return v;}
static double tail(Dp *d,int i,uint64_t k){if(!dcheck(d))return -INFINITY;if(i==d->n)return freeways(d,k);int r[4];unpack(k,r);if(r[0]+r[1]+r[2]+r[3]>d->free_n+d->suffix[i])return -INFINITY;uint64_t key=1+(k|((uint64_t)i<<44));unsigned p=hash64(key);while(d->memo[p].key&&d->memo[p].key!=key)p=(p+1)&DMASK;if(d->memo[p].key)return d->memo[p].val;double ans=-INFINITY;Hist *h=d->hist[i];for(int j=0;j<h->nb&&!d->aborted;j++){uint64_t q;if(!subtract(k,h->bins[j].key,&q))continue;double a=tail(d,i+1,q);if(isfinite(a))ans=ladd(ans,a+log(h->bins[j].count));}if(d->aborted)return -INFINITY;/* recursion can occupy the earlier empty slot */p=hash64(key);while(d->memo[p].key&&d->memo[p].key!=key)p=(p+1)&DMASK;if(!d->memo[p].key){d->memo[p]=(Memo){key,ans};d->used++;}return ans;}
typedef struct{uint64_t key;double val;} State;
static int typed_global(const Board *b,uint8_t *masks,double *scores,uint8_t *quality,int ms){
 if(!b->has_counts)return 0;double end=count_ms()+ms;Hist *hs[N]={0};int nh=0,freeids[N],nf=0,queue[N],result=0,rem[4];uint8_t seen[N]={0},seenf[F]={0};
 for(int t=0;t<4;t++){rem[t]=b->cap[t+1]-b->fixed[t+1];if(rem[t]<0)return -1;}
 for(int j=0;j<b->n;j++)if(b->hidden[j]&&pop(b->masks[j])>1&&!seen[j]){if(!b->links[j].n&&b->masks[j]==31){freeids[nf++]=j;continue;}Group g={0};int head=0,q=1;queue[0]=j;seen[j]=1;while(head<q){int v=queue[head++];Links l=b->links[v];for(int k=0;k<l.n;k++){int f=l.ids[k];if(seenf[f])continue;seenf[f]=1;g.fac_ids[g.factor_count++]=f;Factor a=b->fac[f];for(int t=0;t<a.n;t++){int u=a.vs[t];if(!seen[u]){seen[u]=1;queue[q++]=u;}}}}if(q>24||nh>=300||count_ms()>end)goto done;g.n=q;memcpy(g.ids,queue,q*sizeof(int));int st=0;Hist *h=hist_get(b,&g,end,&st);if(st<0){result=-1;goto done;}if(!h)goto done;hs[nh++]=h;}
 for(int i=1;i<nh;i++){Hist *h=hs[i];int j=i;while(j&&hs[j-1]->nb<h->nb){hs[j]=hs[j-1];j--;}hs[j]=h;}
 Dp *d=calloc(1,sizeof(Dp));State *cur=malloc(DLIMIT*sizeof(State)),*next=malloc(DLIMIT*sizeof(State));uint32_t *imap=calloc(DMAP,sizeof(uint32_t));double (*nums)[5]=malloc((size_t)b->n*sizeof(*nums));double *weights=malloc(HMAX*sizeof(double));if(!d||!cur||!next||!imap||!nums||!weights)goto cleanup;d->memo=calloc(DMAP,sizeof(Memo));if(!d->memo)goto cleanup;d->n=nh;d->free_n=nf;d->hist=hs;d->end=end;for(int i=nh-1;i>=0;i--)d->suffix[i]=d->suffix[i+1]+hs[i]->n;for(int i=1;i<=nf;i++)d->logfac[i]=d->logfac[i-1]+log(i);for(int i=0;i<b->n;i++)for(int t=0;t<5;t++)nums[i][t]=-INFINITY;
 uint64_t start=rkey(rem);double den=tail(d,0,start);if(d->aborted)goto cleanup;if(!isfinite(den)){result=-1;goto cleanup;}int nc=1;cur[0]=(State){start,0};
 for(int i=0;i<nh;i++){Hist *h=hs[i];int nn=0;memset(imap,0,DMAP*sizeof(uint32_t));for(int e=0;e<h->nb;e++)weights[e]=-INFINITY;
  for(int j=0;j<nc&&!d->aborted;j++)for(int e=0;e<h->nb&&!d->aborted;e++){if(!dcheck(d))break;uint64_t k;if(!subtract(cur[j].key,h->bins[e].key,&k))continue;double v=tail(d,i+1,k);if(!isfinite(v))continue;weights[e]=ladd(weights[e],cur[j].val+v);unsigned p=hash64(k);while(imap[p]&&next[imap[p]-1].key!=k)p=(p+1)&DMASK;double u=cur[j].val+log(h->bins[e].count);if(!imap[p]){if(nn==DLIMIT){d->aborted=1;break;}next[nn]=(State){k,u};imap[p]=++nn;}else{int a=imap[p]-1;next[a].val=ladd(next[a].val,u);}}
  if(d->aborted)goto cleanup;for(int e=0;e<h->nb;e++)if(isfinite(weights[e]))for(int j=0;j<h->n;j++)for(int t=0;t<5;t++){unsigned v=h->bins[e].nums[j][t];if(v)nums[h->ids[j]][t]=ladd(nums[h->ids[j]][t],weights[e]+log(v));}State *tmp=cur;cur=next;next=tmp;nc=nn;
 }
 if(nf){double f[5]={-INFINITY,-INFINITY,-INFINITY,-INFINITY,-INFINITY};for(int i=0;i<nc;i++){int a[5];unpack(cur[i].key,a+1);a[0]=nf-a[1]-a[2]-a[3]-a[4];double v=cur[i].val+freeways(d,cur[i].key);for(int t=0;t<5;t++)if(a[t]>0)f[t]=ladd(f[t],v+log((double)a[t]/nf));}for(int i=0;i<nf;i++)memcpy(nums[freeids[i]],f,sizeof(f));}
 /* Validate all supports before committing any proof. */
 for(int i=0;i<b->n;i++)if(b->hidden[i]&&one(b->masks[i])<0){int m=0;for(int t=0;t<5;t++)if(isfinite(nums[i][t]))m|=1<<t;if(!m||!(m&masks[i]))goto cleanup;}
 for(int i=0;i<b->n;i++)if(b->hidden[i]){int t0=one(b->masks[i]);if(t0>=0){for(int t=0;t<5;t++)scores[i*5+t]=(t==t0);}else{int m=0;for(int t=0;t<5;t++){if(isfinite(nums[i][t])){m|=1<<t;scores[i*5+t]=fmax(1e-300,exp(fmin(0,nums[i][t]-den)));}else scores[i*5+t]=0;}masks[i]&=m;}quality[i]=2;}result=2;
 cleanup:if(d)free(d->memo);free(d);free(cur);free(next);free(imap);free(nums);free(weights);
 done:for(int i=0;i<nh;i++)hist_release(hs[i]);return result;
}

/* Returns 2 for globally exact counts, 1 for at least one completed local
 * component, 0 for budget/large components, -1 only for proven contradiction. */
int cw_native_count(int w,int h,int mode,const int16_t *clues,uint8_t *masks,const int32_t *counts,double *scores,uint8_t *quality,const double *prior){
 if(w<1||h<1||w>40||h>30)return 0;Board *b=calloc(1,sizeof(*b));if(!b)return 0;b->w=w;b->h=h;b->n=w*h;b->mode=mode;b->clues=clues;uint8_t input_masks[N];memcpy(input_masks,masks,(size_t)b->n);b->masks=input_masks;b->has_counts=counts!=NULL;
 int hidden=0;for(int j=0;j<b->n;j++)hidden+=clues[j]==-101;
 if(counts){b->cap[0]=hidden;for(int t=1;t<5;t++){b->cap[t]=counts[t-1];b->cap[0]-=b->cap[t];}for(int t=0;t<5;t++)if(b->cap[t]<0){free(b);return -1;}}
 prepare(b);for(int t=0;t<5;t++)if(counts&&b->fixed[t]>b->cap[t]){free(b);return -1;}
 int typed=typed_global(b,masks,scores,quality,1800);if(typed!=0){free(b);return typed;}
 uint64_t budget=350000;Group g={0};int global_possible=counts!=NULL;
 for(int j=0;j<b->n;j++)if(b->hidden[j]&&pop(masks[j])>1){if(!b->links[j].n&&masks[j]==31&&counts)g.free_ids[g.free_n++]=j;else if(g.n<V)g.ids[g.n++]=j;else global_possible=0;}
 if(global_possible&&g.n<=26){g.exact=1;for(int k=0;k<b->nf;k++)g.fac_ids[g.factor_count++]=k;int ret=solve_group(b,&g,masks,scores,quality,&budget,prior,0);if(ret!=0){free(b);return ret;}}
 uint8_t seen[N]={0},seenf[F]={0};int queue[N],result=0;
 for(int seed=0;seed<b->n;seed++){if(budget<500||seen[seed]||!b->hidden[seed]||pop(masks[seed])<=1||!b->links[seed].n)continue;memset(&g,0,sizeof(g));int head=0,tail=1;queue[0]=seed;seen[seed]=1;
  while(head<tail){int j=queue[head++];Links l=b->links[j];for(int k=0;k<l.n;k++){int f=l.ids[k];if(seenf[f])continue;seenf[f]=1;g.fac_ids[g.factor_count++]=f;Factor a=b->fac[f];for(int v=0;v<a.n;v++){int u=a.vs[v];if(!seen[u]){seen[u]=1;queue[tail++]=u;}}}}
  if(tail>26)continue;g.n=tail;memcpy(g.ids,queue,(size_t)tail*sizeof(int));int ret=solve_group(b,&g,masks,scores,quality,&budget,prior,0);if(ret<0){free(b);return -1;}if(ret>0)result=1;
 }
 free(b);return result;
}
/* Reference stage dispatch. Never introduce weighted fallback here. */
int cw_typed_stage(int w,int h,int mode,const int16_t *clues,uint8_t *masks,const int32_t *counts,double *scores,uint8_t *quality,int ms,int small){
 if(w<1||h<1||w>40||h>30||!counts||ms<=0)return 0;Board *b=calloc(1,sizeof(*b));if(!b)return 0;b->w=w;b->h=h;b->n=w*h;b->mode=mode;b->clues=clues;uint8_t input[N];memcpy(input,masks,b->n);b->masks=input;b->has_counts=1;for(int j=0;j<b->n;j++)b->cap[0]+=clues[j]==-101;for(int t=1;t<5;t++){b->cap[t]=counts[t-1];b->cap[0]-=b->cap[t];}for(int t=0;t<5;t++)if(b->cap[t]<0){free(b);return -1;}prepare(b);for(int t=0;t<5;t++)if(b->fixed[t]>b->cap[t]){free(b);return -1;}int ret=0;
 if(!small)ret=typed_global(b,masks,scores,quality,ms);
 else{Group g={.exact=1};for(int j=0;j<b->n;j++)if(b->hidden[j]&&pop(input[j])>1){if(!b->links[j].n&&input[j]==31)g.free_ids[g.free_n++]=j;else{if(g.n==14){free(b);return 0;}g.ids[g.n++]=j;}}for(int i=0;i<b->nf;i++)g.fac_ids[g.factor_count++]=i;uint64_t budget=100000;double prior[5]={1,1,1,1,1};ret=solve_group(b,&g,masks,scores,quality,&budget,prior,count_ms()+ms);if(ret==2)for(int j=0;j<b->n;j++)if(b->hidden[j]&&one(input[j])>=0){int t0=one(input[j]);for(int t=0;t<5;t++)scores[5*j+t]=t==t0;quality[j]=2;}}
 free(b);return ret;
}
/* Global tentative flag assignment. The 5 capacities include safe squares;
 * every edge is restricted to the proven domain. Existing flags are not facts. */
typedef struct {int to,next,cap;double cost;} Edge;
#define EMAX (N*12+32)
#define VN (N+7)
static void add_edge(Edge *e,int *head,int *ne,int a,int b,int cap,double cost){int k=*ne;e[k]=(Edge){b,head[a],cap,cost};head[a]=k;e[k+1]=(Edge){a,head[b],0,-cost};head[b]=k+1;*ne+=2;}
int cw_assign_flags(int n,const int16_t *clues,const uint8_t *masks,const double *scores,const uint8_t *flags,const int32_t *counts,uint8_t *out){
 if(n<1||n>N)return 0;memset(out,0,(size_t)n);int nn=0,ids[N],cap[5]={0};
 for(int i=0;i<n;i++)if(clues[i]==-101)ids[nn++]=i;
 if(!counts){for(int k=0;k<nn;k++){int i=ids[k];if(masks[i]&1)continue;double best=-1;for(int t=1;t<5;t++)if(masks[i]&(1<<t)){double v=scores[i*5+t]+(flags[i]==t?.035:0);if(v>best){best=v;out[i]=t;}}}return 1;}
 cap[0]=nn;for(int t=1;t<5;t++){cap[t]=counts[t-1];cap[0]-=cap[t];}for(int t=0;t<5;t++)if(cap[t]<0)return 0;
 Edge *edges=malloc(sizeof(Edge)*EMAX);if(!edges)return 0;int head[VN],ne=0,source=nn+5,sink=nn+6,vertices=nn+7;for(int i=0;i<vertices;i++)head[i]=-1;
 for(int k=0;k<nn;k++){int i=ids[k];add_edge(edges,head,&ne,source,k,1,0);for(int t=0;t<5;t++)if(masks[i]&(1<<t)){double prob=scores[i*5+t];if(!isfinite(prob)||prob<1e-12)prob=1e-12;double cost=-log(MIN(prob,1.0));if(!(masks[i]&1)&&flags[i]==t)cost=MAX(0,cost-.035);add_edge(edges,head,&ne,k,nn+t,1,cost);}}
 for(int t=0;t<5;t++)add_edge(edges,head,&ne,nn+t,sink,cap[t],0);
 for(int flow=0;flow<nn;flow++){
  double dist[VN];int prev[VN],queue[VN+1];uint8_t queued[VN]={0};for(int i=0;i<vertices;i++){dist[i]=1e100;prev[i]=-1;}dist[source]=0;int qh=0,qt=0;queue[qt++]=source;queued[source]=1;
  while(qh!=qt){int v=queue[qh];qh=(qh+1)%(VN+1);queued[v]=0;for(int k=head[v];k!=-1;k=edges[k].next){Edge z=edges[k];if(z.cap<=0||dist[v]+z.cost>=dist[z.to]-1e-10)continue;dist[z.to]=dist[v]+z.cost;prev[z.to]=k;if(!queued[z.to]){queue[qt]=z.to;qt=(qt+1)%(VN+1);queued[z.to]=1;}}}
  if(prev[sink]<0){free(edges);return 0;}for(int v=sink;v!=source;){int k=prev[v];edges[k].cap--;edges[k^1].cap++;v=edges[k^1].to;}
 }
 for(int k=0;k<nn;k++){int i=ids[k];if(masks[i]&1)continue;for(int e=head[k];e!=-1;e=edges[e].next){int t=edges[e].to-nn;if(t>=1&&t<=4&&edges[e].cap==0){out[i]=t;break;}}}
 free(edges);return 1;
}
