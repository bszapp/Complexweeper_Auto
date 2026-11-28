// Native reference pipeline, with Zig fallback propagation for unknown inventory.
// Only a proven domain excluding all mine values can be a certain-safe click.
const std = @import("std");
const m = @import("model.zig");
const N = m.max_cells;
extern fn cw_native_count(c_int,c_int,c_int,[*]const i16,[*]u8,?[*]const i32,[*]f64,[*]u8,[*]const f64) c_int;
extern fn cw_policy_select(c_int,c_int,[*]const i16,[*]const u8,[*]const f64,[*]const u8,c_int,c_int,[*]i32) c_int;
extern fn cw_policy_flags(c_int,[*]const i16,[*]const u8,[*]const f64,[*]const u8,[*]const u8,[*]const f64,[*]const u8,c_int,?[*]const i32,c_int,[*]i32,[*]u8) c_int;
extern fn cw_type_refine(c_int,c_int,c_int,[*]const i16,[*]u8,?[*]const i32,[*]f64,[*]u8,c_int) c_int;
extern fn cw_pair_proof(c_int,c_int,c_int,[*]const i16,[*]u8,c_int) c_int;
extern fn cw_cluster_bp(c_int,c_int,c_int,[*]const i16,[*]u8,?[*]const i32,[*]f64,[*]f64,c_int) c_int;
extern fn cw_message_reset() void;
extern fn cw_clock_ms() i64;
extern fn cw_risk_refine(c_int,c_int,c_int,[*]const i16,[*]u8,[*]f64,[*]const f64,c_int) c_int;
extern fn cw_reference_solve(c_int,c_int,c_int,[*]const i16,[*]u8,[*]const i32,[*]f64,[*]u8,[*]f64,[*]u8,c_int,[*]i32) c_int;
const K = 5;
const M = 17*17*2;
const Dist = [K]f64;
const Grid = [M]f64;
const Factor = struct { clue: i16, n: usize, vars: [8]usize = undefined };
const Ref = struct { f: usize, k: usize };
const Link = struct { n: usize = 0, list: [8]Ref = undefined };
pub const Result = struct {
    mask: [N]u8 = [_]u8{31} ** N,
    risk: [N]f64 = [_]f64{0.5} ** N,
    types: [N]Dist = [_]Dist{.{0.2,0.2,0.2,0.2,0.2}} ** N,
    precise: [N]bool = [_]bool{false} ** N,
    type_scores: [N]Dist = [_]Dist{.{0,0,0,0,0}} ** N,
    type_available: [N]u8 = [_]u8{0} ** N,
    type_refined: usize = 0, risk_refined: usize = 0,
    counted: usize = 0,
    stage: i32 = 0,
    stages: [12]i32 = [_]i32{0} ** 12,
    global_exact: bool = false,
    risks_ready: bool = false,
    consistent: bool = true,
    safe: usize = 0, mines: usize = 0, sweeps: usize = 0, pairs: usize = 0,
};
fn idx(x: i32, y: i32, used: usize) usize { return (@as(usize,@intCast(x+8))*17+@as(usize,@intCast(y+8)))*2+used; }
fn norm(d: *Dist, mask: u8) void {
    var sum: f64 = 0;
    for (0..K) |t| { if (!m.has(mask,t)) d[t] = 0; sum += d[t]; }
    if (sum > 0 and std.math.isFinite(sum)) { for (d) |*p| p.* /= sum; }
    else { for (0..K) |t| d[t] = if (m.has(mask,t)) 1.0/@as(f64,@floatFromInt(@max(@popCount(mask),1))) else 0; }
}
fn messages(f: Factor, mode: m.Mode, incoming: *const [8]Dist, out: *[8]Dist) bool {
    // DP on (real sum, imaginary sum, any mine). 5^8 possibilities collapse to 578 states.
    var fw: [9]Grid = [_]Grid{[_]f64{0} ** M} ** 9;
    var bw: [9]Grid = [_]Grid{[_]f64{0} ** M} ** 9;
    fw[0][idx(0,0,0)] = 1;
    for (0..f.n) |i| {
        const r: i32 = @intCast(i);
        var x = -r; while (x <= r) : (x += 1) {
            var y = -r; while (y <= r) : (y += 1) {
                if (@abs(x)+@abs(y)>@as(u32,@intCast(r))) continue;
                for (0..2) |used| {
                    const p=fw[i][idx(x,y,used)]; if(p==0) continue;
                    for (0..K) |t| {
                        const q=incoming[i][t]; if(q==0) continue;
                        fw[i+1][idx(x+m.vectors[t][0],y+m.vectors[t][1],used | @intFromBool(t!=0))] += p*q;
                    }
                }
            }
        }
    }
    var total: f64 = 0;
    const r: i32 = @intCast(f.n);
    var x = -r; while(x<=r):(x+=1) { var y = -r; while(y<=r):(y+=1) {
        if (@abs(x)+@abs(y)>@as(u32,@intCast(r))) continue;
        for (0..2) |used| {
            if(m.allowed(mode,f.clue,x,y,used!=0)) { bw[f.n][idx(x,y,used)]=1; total+=fw[f.n][idx(x,y,used)]; }
        }
    }}
    if (total==0) return false;
    var i=f.n;
    while(i>0) {
        i-=1; out[i]=[_]f64{0} ** K;
        const rr:i32=@intCast(i);
        x=-rr; while(x<=rr):(x+=1) { var y = -rr; while(y<=rr):(y+=1) {
            if(@abs(x)+@abs(y)>@as(u32,@intCast(rr))) continue;
            for(0..2) |used| {
                const a=idx(x,y,used);
                for(0..K) |t| {
                    const q=bw[i+1][idx(x+m.vectors[t][0],y+m.vectors[t][1],used | @intFromBool(t!=0))];
                    bw[i][a]+=q*incoming[i][t]; out[i][t]+=fw[i][a]*q;
                }
            }
        }}
    }
    return true;
}
const CacheEntry = struct { key: u64 = 0, support: [8]u8 = [_]u8{0} ** 8, valid: bool = false, satisfiable: bool = false };
pub const Solver = struct {
    cache: [65536]CacheEntry = [_]CacheEntry{.{}} ** 65536,
    factors: [N]Factor = undefined,
    links: [N]Link = [_]Link{.{}} ** N,
    factor_count: usize = 0,
    msg: [N][8]Dist = undefined,
    prior: Dist = [_]f64{0.2} ** K,
    previous: m.Board = .{},
    previous_mask: [N]u8 = [_]u8{31} ** N,
    history_valid: bool = false,
    history_reused: usize = 0,
    // Initialize a BSS-backed Solver without emitting a full struct image.
    pub fn init(self:*Solver) void {
        self.prior=[_]f64{0.2} ** K;
        @memset(self.previous_mask[0..],31);
        self.factor_count=0;
        self.history_valid=false;
        self.history_reused=0;
    }
    pub fn resetHistory(self:*Solver) void {self.history_valid=false;self.history_reused=0;cw_message_reset();}
    fn seedDomains(self:*Solver,b:*const m.Board,r:*Result) void {
        self.history_reused=0;
        if(!self.history_valid or self.previous.w!=b.w or self.previous.h!=b.h or self.previous.mode!=b.mode or !std.meta.eql(self.previous.counts,b.counts))return;
        for(self.previous.cells[0..b.n()],0..) |c,i| {
            if(c.clue!=m.covered and c.clue!=b.cells[i].clue)return;
            if(c.clue==m.covered and b.cells[i].clue!=m.covered and self.previous_mask[i]&1==0)return;
        }
        for(b.cells[0..b.n()],0..) |c,i| {if(c.clue==m.covered and self.previous_mask[i]!=31){r.mask[i]=self.previous_mask[i];self.history_reused+=1;}}
    }
    fn remember(self:*Solver,b:*const m.Board,r:*const Result)void{
        if(!r.consistent){self.history_valid=false;return;}
        self.previous=b.*;self.previous_mask=r.mask;self.history_valid=true;
    }
    pub fn build(self:*Solver,b:*const m.Board) void {
        self.factor_count=0;
        for (self.links[0..b.n()]) |*l| l.n=0;
        for (b.cells[0..b.n()],0..) |c,i| {
            if(c.clue==m.covered or c.clue==m.terminal) continue;
            var f=Factor{.clue=c.clue,.n=0}; var nb:[8]usize=undefined;
            for(b.nbrs(i,&nb)) |j| { if (b.cells[j].clue==m.covered) { f.vars[f.n]=j; f.n+=1; } }
            self.factors[self.factor_count]=f;
            for(f.vars[0..f.n],0..) |v,k| { const l=&self.links[v];l.list[l.n]=.{.f=self.factor_count,.k=k};l.n+=1; }
            self.factor_count+=1;
        }
    }
    fn supports(self:*Solver, f:Factor, mode:m.Mode, mask:*const [N]u8, support:*[8]u8) bool {
        if(f.n==0)return m.allowed(mode,f.clue,0,0,false);
        if(f.clue==m.blank){support.*=[_]u8{0} ** 8;for(f.vars[0..f.n],0..)|v,k|{if(mask[v]&1==0)return false;support[k]=1;}return true;}
        var key:u64 = @as(u64,@intCast(f.clue+103)) | (@as(u64,@intFromEnum(mode))<<8) | (@as(u64,f.n)<<9);
        var inc:[8]Dist=undefined; var outs:[8]Dist=undefined;
        for(f.vars[0..f.n],0..) |v,k| {
            key |= @as(u64,mask[v]) << @as(u6,@intCast(13+k*5));
            for(0..K)|t| inc[k][t]=if(m.has(mask[v],t)) 1 else 0;
        }
        const hash=(key*%0x9e3779b97f4a7c15) ^ (key>>21);
        const slot=&self.cache[@as(usize,@intCast(hash>>48))];
        if(slot.valid and slot.key==key) {support.*=slot.support;return slot.satisfiable;}
        support.*=[_]u8{0} ** 8;
        const ok=messages(f,mode,&inc,&outs);
        if(ok) for(f.vars[0..f.n],0..) |v,k| { for(0..K)|t| {if(m.has(mask[v],t) and outs[k][t]>0) support[k]|=m.bit(t);} };
        slot.*=.{.key=key,.support=support.*,.valid=true,.satisfiable=ok};return ok;
    }
    fn countBounds(b:*const m.Board,r:*Result,changed:*bool) bool {
        const counts=b.counts orelse return true;
        const total=counts[0]+counts[1]+counts[2]+counts[3];
        if(total>b.unopened())return false;
        const cap=[5]usize{b.unopened()-total,counts[0],counts[1],counts[2],counts[3]};
        for(1..31)|subset| {
            const bits:u8=@intCast(subset);
            var target:usize=0;for(0..5)|t|{if(m.has(bits,t))target+=cap[t];}
            var min:usize=0;var max:usize=0;
            for(b.cells[0..b.n()],0..) |c,i| { if(c.clue==m.covered) {
                const d=r.mask[i]; if(d&bits!=0) max+=1; if(d&~bits==0) min+=1;
            } }
            if(target<min or target>max) return false;
            for(b.cells[0..b.n()],0..) |c,i| { if(c.clue==m.covered) {
                const d=r.mask[i]; var q=d;
                if(target==min and d&~bits!=0) q &= ~bits;
                if(target==max and d&bits!=0) q &= bits;
                if(q==0) return false;
                if(q!=d) {r.mask[i]=q;changed.*=true;}
            } }
        }
        return true;
    }
    fn propagate(self:*Solver,b:*const m.Board,r:*Result) bool {
        for(0..32) |_| {
            var changed=false;
            if(!countBounds(b,r,&changed)) return false;
            for(self.factors[0..self.factor_count]) |f| {
                var support:[8]u8=undefined;
                if(!self.supports(f,b.mode,&r.mask,&support)) return false;
                for(f.vars[0..f.n],0..) |v,k| {
                    const d=r.mask[v]&support[k]; if(d==0) return false;
                    if(d!=r.mask[v]) {r.mask[v]=d;changed=true;}
                }
            }
            if(!changed) break;
        }
        return true;
    }
    const Pair = struct {
        n:usize=0, vars:[16]usize=undefined, masks:[16]u8=undefined,
        a:[16]bool=[_]bool{false} ** 16, b:[16]bool=[_]bool{false} ** 16,
        support:[16]u8=[_]u8{0} ** 16, assignment:[16]usize=undefined,
        mode:m.Mode, ca:i16, cb:i16, count:usize=0,
        fn visit(self:*Pair,k:usize,x:i32,y:i32,u:i32,v:i32,ma:bool,mb:bool) void {
            if(k==self.n) {
                if(m.allowed(self.mode,self.ca,x,y,ma) and m.allowed(self.mode,self.cb,u,v,mb)) {
                    self.count+=1;for(0..self.n)|j| self.support[j]|=m.bit(self.assignment[j]);
                } return;
            }
            for(0..K)|t| { if(!m.has(self.masks[k],t)) continue; self.assignment[k]=t;
                const dx=m.vectors[t][0]; const dy=m.vectors[t][1];
                self.visit(k+1,x+(if(self.a[k]) dx else 0),y+(if(self.a[k]) dy else 0),u+(if(self.b[k]) dx else 0),v+(if(self.b[k]) dy else 0),ma or (self.a[k] and t!=0),mb or (self.b[k] and t!=0));
            }
        }
    };
    fn pairs(self:*Solver,b:*const m.Board,r:*Result) bool {
        var work:usize=0;
        for(self.factors[0..self.factor_count],0..) |a,ai| {
            var seen:[N]bool=[_]bool{false} ** N;
            for(a.vars[0..a.n])|v| {for(self.links[v].list[0..self.links[v].n])|ref| {
                if(ref.f<=ai or seen[ref.f]) continue; seen[ref.f]=true;
                const c=self.factors[ref.f]; var p=Pair{.mode=b.mode,.ca=a.clue,.cb=c.clue};
                for(a.vars[0..a.n])|j| {p.vars[p.n]=j;p.masks[p.n]=r.mask[j];p.a[p.n]=true;p.n+=1;}
                for(c.vars[0..c.n])|j| {
                    var k:usize=0;while(k<p.n and p.vars[k]!=j):(k+=1){}
                    if(k==p.n){p.vars[k]=j;p.masks[k]=r.mask[j];p.n+=1;}p.b[k]=true;
                }
                var prod:usize=1; for(p.masks[0..p.n])|d|{prod*=@max(@popCount(d),1);if(prod>40000)break;}
                if(prod>40000 or work+prod>600000) continue;
                work+=prod;r.pairs+=1;p.visit(0,0,0,0,0,false,false);
                if(p.count==0) return false;
                for(p.vars[0..p.n],0..)|j,k| r.mask[j]&=p.support[k];
            }}
            if(work>=600000) break;
        }
        return self.propagate(b,r);
    }
    fn incoming(self:*Solver,r:*const Result,v:usize,except:usize) Dist {
        var d=self.prior;
        const l=self.links[v];
        for(l.list[0..l.n])|ref| { if(ref.f==except) continue; for(0..K)|t| d[t]*=@max(self.msg[ref.f][ref.k][t],1e-12); }
        norm(&d,r.mask[v]);return d;
    }
    fn probabilities(self:*Solver,b:*const m.Board,r:*Result,sweep_limit:usize) void {
        const n=b.unopened();if(n==0)return;
        const nf:f64=@floatFromInt(n);
        self.prior=.{0.8,0.05,0.05,0.05,0.05};
        if(b.counts)|c| {
            var sum:f64=0;for(1..5)|t|{self.prior[t]=@as(f64,@floatFromInt(c[t-1]))/nf;sum+=self.prior[t];}self.prior[0]=@max(0,1-sum);
        }
        for(self.msg[0..self.factor_count])|*row|{for(row)|*d|d.*=[_]f64{0.2} ** K;}
        for(0..sweep_limit)|sweep| {
            for(self.factors[0..self.factor_count],0..)|f,fi| {
                var unresolved:usize=0;for(f.vars[0..f.n])|v|{if(@popCount(r.mask[v])>1)unresolved+=1;}
                if(unresolved==0)continue;
                var inc:[8]Dist=undefined;var out:[8]Dist=undefined;
                for(f.vars[0..f.n],0..)|v,k|inc[k]=self.incoming(r,v,fi);
                if(!messages(f,b.mode,&inc,&out)) continue;
                for(f.vars[0..f.n],0..)|v,k|{norm(&out[k],r.mask[v]);for(0..K)|t|self.msg[fi][k][t]=0.55*out[k][t]+0.45*self.msg[fi][k][t];}
            }
            var sums:Dist=[_]f64{0} ** K;
            for(b.cells[0..b.n()],0..)|c,v|{if(c.clue!=m.covered)continue;const d=self.incoming(r,v,N);r.types[v]=d;for(0..K)|t|sums[t]+=d[t];}
            // Iterative field calibration; count constraints are exact in propagation, approximate here.
            if(b.counts)|c| {
                const target:Dist=.{nf-@as(f64,@floatFromInt(c[0]+c[1]+c[2]+c[3])),@floatFromInt(c[0]),@floatFromInt(c[1]),@floatFromInt(c[2]),@floatFromInt(c[3])};
                for(0..K)|t| self.prior[t]*=@exp(@max(-0.6,@min(0.6,@log((target[t]+0.1)/(sums[t]+0.1))*0.65)));norm(&self.prior,31);
            }
            r.sweeps=sweep+1;
        }
    }
    fn anySafe(b:*const m.Board,r:*const Result)bool{
        for(b.cells[0..b.n()],0..)|c,i|{if(c.clue==m.covered and r.mask[i]==1)return true;}return false;
    }
    // Refute a small set of the lowest-risk candidates across all clues and
    // all type quotas. An unfinished proof never changes a domain.
    fn refuteBranch(self:*Solver,b:*const m.Board,trial:*Result,base:*const [N]u8,root:usize,depth:usize,deadline:i64,steps:*usize) bool {
        if(cw_clock_ms()>=deadline or steps.*>=160000)return false;
        steps.*+=self.factor_count;
        if(!self.propagate(b,trial))return true;
        if(depth==0 or cw_clock_ms()>=deadline)return false;
        var best:?usize=null;var score:i64=999999;
        for(b.cells[0..b.n()],0..)|c,j|{
            if(c.clue!=m.covered or @popCount(trial.mask[j])<2 or self.links[j].n==0)continue;
            const dx=@as(i64,@intCast(j%b.w))-@as(i64,@intCast(root%b.w));const dy=@as(i64,@intCast(j/b.w))-@as(i64,@intCast(root/b.w));
            const q=@as(i64,@intCast(@popCount(trial.mask[j])))*50+@as(i64,@intCast(@abs(dx)+@abs(dy)))*6-@as(i64,@intCast(self.links[j].n))*6-(if(trial.mask[j]!=base[j]) @as(i64,25) else 0);
            if(q<score){score=q;best=j;}
        }
        const j=best orelse return false;const mask=trial.mask[j];
        if(mask&1!=0 and mask&30!=0){for([2]u8{1,mask&30})|q|{var next:Result=.{};next.mask=trial.mask;next.mask[j]=q;if(!self.refuteBranch(b,&next,base,root,depth-1,deadline,steps))return false;}return true;}
        for(0..5)|t|{if(!m.has(mask,t))continue;var next:Result=.{};next.mask=trial.mask;next.mask[j]=m.bit(t);if(!self.refuteBranch(b,&next,base,root,depth-1,deadline,steps))return false;}
        return true;
    }
    fn globalRefute(self:*Solver,b:*const m.Board,r:*Result)bool{
        var rank:[N]usize=undefined;var n:usize=0;
        for(b.cells[0..b.n()],0..)|c,i|{if(c.clue==m.covered and r.mask[i]&1!=0 and r.mask[i]&30!=0 and self.links[i].n>0){rank[n]=i;n+=1;}}
        for(1..@max(n,1))|i|{const j=rank[i];var k=i;while(k>0 and (r.risk[rank[k-1]]>r.risk[j] or (r.risk[rank[k-1]]==r.risk[j] and self.links[rank[k-1]].n<self.links[j].n))):(k-=1){rank[k]=rank[k-1];}rank[k]=j;}
        const end=cw_clock_ms()+1400;var steps:usize=0;
        for([3]usize{0,2,4},[3]usize{140,45,20},[3]i64{40,70,130})|depth,limit,ms|{
            var found=false;
            for(rank[0..@min(n,limit)])|i|{
                if(cw_clock_ms()>=end or steps>=160000)break;
                if(r.mask[i]&1==0 or r.mask[i]&30==0)continue;
                var trial:Result=.{};trial.mask=r.mask;trial.mask[i]&=30;
                if(self.refuteBranch(b,&trial,&r.mask,i,depth,@min(end,cw_clock_ms()+ms),&steps)){r.mask[i]=1;found=true;if(!self.propagate(b,r))return false;}
            }
            if(found or cw_clock_ms()>=end or steps>=160000)break;
        }return true;
    }
    fn refineCount(self:*Solver,b:*const m.Board,r:*Result)bool{
        var clues:[N]i16=undefined;var counts:[4]i32=undefined;
        for(b.cells[0..b.n()],0..)|c,i|clues[i]=c.clue;
        const cp:?[*]const i32=if(b.counts)|ct|blk:{for(ct,0..)|v,k|counts[k]=@intCast(v);break :blk counts[0..].ptr;}else null;
        var quality:[N]u8=[_]u8{0} ** N;
        const ret=cw_native_count(@intCast(b.w),@intCast(b.h),@intFromEnum(b.mode),&clues,&r.mask,cp,@ptrCast(&r.types),&quality,&self.prior);
        if(ret<0)return false;r.global_exact=ret==2;
        for(quality[0..b.n()],0..)|q,i|{if(q!=0)r.counted+=1;if(q==2)r.precise[i]=true;}
        return self.propagate(b,r);
    }
    fn finalize(b:*const m.Board,r:*Result)void{
        r.safe=0;r.mines=0;
        for(b.cells[0..b.n()],0..)|c,i| {
            if(c.clue!=m.covered){r.risk[i]=0;continue;}
            norm(&r.types[i],r.mask[i]);
            if(r.mask[i]==1){r.safe+=1;r.risk[i]=0;r.types[i]=.{1,0,0,0,0};r.precise[i]=true;}
            else if(r.mask[i]&1==0){r.mines+=1;r.risk[i]=1;r.precise[i]=true;}
            else if(r.precise[i])r.risk[i]=@max(1e-12,@min(1-1e-12,1-r.types[i][0]));
        }
    }
    fn resetResult(r:*Result) void {
        @memset(r.mask[0..],31);
        for(&r.risk)|*x| x.*=0.5;
        for(&r.types)|*d| d.*=[_]f64{0.2} ** K;
        @memset(r.precise[0..],false);
        for(&r.type_scores)|*d| d.*=[_]f64{0} ** K;
        @memset(r.type_available[0..],0);
        r.type_refined=0;r.risk_refined=0;r.counted=0;
        r.stage=0;@memset(r.stages[0..],0);
        r.global_exact=false;r.risks_ready=false;r.consistent=true;
        r.safe=0;r.mines=0;r.sweeps=0;r.pairs=0;
    }
    pub fn solve(self:*Solver,b:*const m.Board,r:*Result) void {
        resetResult(r);self.seedDomains(b,r);defer self.remember(b,r);
        for(b.cells[0..b.n()],0..)|c,i|{if(c.clue!=m.covered)r.mask[i]=1;}
        if(b.counts)|ct|{
            var clues:[N]i16=undefined;var counts:[4]i32=undefined;
            for(b.cells[0..b.n()],0..)|c,i|clues[i]=c.clue;
            for(ct,0..)|v,k|counts[k]=@intCast(v);
            var exact:[N]u8=[_]u8{0} ** N;
            const ret=cw_reference_solve(@intCast(b.w),@intCast(b.h),@intFromEnum(b.mode),&clues,&r.mask,&counts,&r.risk,&exact,@ptrCast(&r.type_scores),&r.type_available,6500,&r.stages);
            if(ret!=1){r.consistent=false;return;}
            r.stage=r.stages[0];r.global_exact=r.stages[1]!=0;
            r.pairs=@intCast(@max(0,r.stages[2]));r.sweeps=@intCast(@max(0,r.stages[5]));
            r.risk_refined=@intCast(@max(0,r.stages[6]));r.type_refined=@intCast(@max(0,r.stages[11]));
            for(b.cells[0..b.n()],0..)|c,i|{
                if(c.clue!=m.covered){r.risk[i]=0;continue;}
                r.precise[i]=exact[i]!=0;
                if(r.mask[i]==1)r.safe+=1 else if(r.mask[i]&1==0)r.mines+=1;
                if(std.math.isFinite(r.risk[i])){r.risks_ready=true;if(r.precise[i])r.counted+=1;}
                if(r.type_available[i]!=0)r.types[i]=r.type_scores[i];
            }
            return;
        }
        // No reliable inventory: only publish logically proved facts.
        self.build(b);if(!self.propagate(b,r)){r.consistent=false;return;}
        finalize(b,r);
        for(b.cells[0..b.n()],0..)|c,i|{if(c.clue==m.covered and !r.precise[i])r.risk[i]=std.math.nan(f64);}
    }


};
pub const Plan=struct{clicks:[N]i32=undefined,nclick:usize=0,flags:[N]i32=undefined,targets:[N]u8=undefined,nflag:usize=0};
pub fn planActions(b:*const m.Board,r:*const Result,opening:bool,out:*Plan)bool{
    out.*=.{};var clues:[N]i16=undefined;var flags:[N]u8=undefined;var exact:[N]u8=undefined;var probs:[N]f64=undefined;var counts:[4]i32=undefined;
    for(b.cells[0..b.n()],0..)|c,i|{clues[i]=c.clue;flags[i]=c.flag;exact[i]=@intFromBool(r.precise[i]);probs[i]=if(r.precise[i] or r.risks_ready)r.risk[i] else std.math.nan(f64);}
    const cp:?[*]const i32=if(b.counts)|ct|blk:{for(ct,0..)|val,k|counts[k]=@intCast(val);break :blk counts[0..].ptr;}else null;
    const nc=cw_policy_select(@intCast(b.w),@intCast(b.h),&clues,&flags,&probs,&exact,@intFromBool(opening),0,&out.clicks);out.nclick=@intCast(nc);
    if(!opening){const nf=cw_policy_flags(@intCast(b.n()),&clues,&flags,&probs,&exact,&r.mask,@ptrCast(&r.type_scores),&r.type_available,@intFromBool(r.global_exact),cp,1,&out.flags,&out.targets);if(nf<0)return false;out.nflag=@intCast(nf);}
    return true;
}
