-- Same workloads and inputs as test/backend/perf. All motion inputs and
-- updates are dyadic and exactly representable over this range.
local ffi = require("ffi")
local band = bit.band
ffi.cdef[[
struct timespec { long sec; long nsec; };
int clock_gettime(int, struct timespec *);
]]
local t = ffi.new("struct timespec[1]")
local function now()
    assert(ffi.C.clock_gettime(1,t) == 0)
    return tonumber(t[0].sec)*1e9 + tonumber(t[0].nsec)
end
local function integer(n)
    local x,s = 157,0
    for i=0,n-1 do
        x = band(x*251+17+i,65535)
        s = s+band(x,255)
    end
    return s+x
end
local function primes(n)
    local s = 0
    for i=2,n do
        local d = 2
        while d*d <= i and i%d ~= 0 do d = d+1 end
        if d*d > i then s = s+i end
    end
    return s
end
local function motion(n)
    local x,y,vx,vy = 19.625,64,0.3125,0.75
    for i=1,n do
        x=x+vx
        vy=vy-0.03125
        y=y+vy
        if x<0 or x>256 then vx=-vx end
        if y<0 then y=-y vy=-vy end
    end
    return math.floor(x*65536)+math.floor(y*32)
end
local function fib(n)
    if n<2 then return n end
    return fib(n-1)+fib(n-2)
end
local function array(n)
    local a = {}
    for j=0,15 do a[j]=j*13 end
    local x,s=157,0
    for i=0,n-1 do
        local idx=band(x+i,15)
        x=band(a[idx]+x+7,65535)
        a[idx]=x
        s=s+band(x,255)
    end
    return s+x
end
local jobs = {integer={integer,120000}, primes={primes,8192}, motion={motion,80000},
              fib={fib,24}, array={array,100000}}
local f,n = unpack(jobs[arg[1]])
assert(jit.status())
for i=1,tonumber(arg[2]) do
    local start=now()
    local answer=f(n)
    local dt=now()-start
    print(dt,answer)
end
