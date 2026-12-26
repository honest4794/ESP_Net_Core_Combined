// 用已打包 NCE 測試 guest 契約，獨立從演出 JSON 重建全域選取。
const assert = require('node:assert/strict');
const fs = require('node:fs');
const root = 'example/nightingale/';
function load(module,count) {
  const packed = fs.readFileSync(root+module+'.nce');
  const wasm = new WebAssembly.Module(packed.subarray(packed.readUInt32LE(12)));
  assert.deepEqual(WebAssembly.Module.imports(wasm), []);
  const {memory,nc_declare,nc_bind,nc_init,nc_tick} = new WebAssembly.Instance(wasm).exports;
  const b = Buffer.from(memory.buffer);
  assert.equal(b.length,module==='catalog_effects'?131072:65536);
  assert.equal(nc_declare(),4);
  let end=160;
  const [out,params,schema,clock] = [1,65535,65534,65533].map((id,i)=>{
    const row=32+i*16;
    assert.equal(b.readUInt16LE(row+2),id);
    assert.equal(b[row],1-i%2);
    const pos=(end+15)&~15;
    end=pos+b.readUInt32LE(row+4);
    b.writeUInt32LE(pos,row+8);
    return pos;
  });
  assert.equal(nc_bind(),0);
  assert.equal(nc_init(),0);
  assert.equal(b.readUInt16LE(schema),count);
  assert.notEqual(nc_tick(1,1),0);
  return {b,out,params,schema,clock,nc_tick};
}
const {b,out,params,schema,clock,nc_tick}=load('highlight_effects',3);
const wave = Function('document',fs.readFileSync('web_tools/webmaster/static/js/95-wave.js','utf8')+
  '\nreturn WaveSim;')({addEventListener() {}});
const {lookups,roles,demo,presets,colours,cross,matrices,vu}=JSON.parse(fs.readFileSync(0,'utf8'));
let frames=0;
function rng(x) {
  x ^= x << 13;
  x ^= x >>> 17;
  return (x ^ (x << 5)) >>> 0;
}
for (const {mode,clips,swipe} of roles) {
  const values=mode.params.highlight_effects;
  const {role_id:role,profile,brightness,pixel_n:bytes}=values;
  b[params]=9; b[params+1]=1;
  b.writeUInt16LE(bytes,params+2);
  for(let i=0;i<3;i++){
    const start=schema+b.readUInt16LE(schema+4+9*i);
    const key=b.toString('ascii',start,b.indexOf(0,start));
    assert.ok(Object.hasOwn(values,key));
    b.writeUInt16LE(values[key],params+14+2*i);
  }
  const trail=swipe && wave.rawCompile([swipe]);
  const n=bytes/3;
  let level, speed, last=0;
  const saved=[];
  for(let frame=0;frame<mode.maxF;frame++){
    const ms=frame*20;
    const expected=Buffer.alloc(bytes);
    function emit(i,v){expected.fill(Math.round(v*brightness/255),i*3,i*3+3);}
    if(trail && ms>=2000 && ms<4660)
      for(let i=0;i<n;i++) emit(i,wave.rawValue(trail,frame-100,i,n)>>4);
    for(const c of clips){
      const at=c.atMs??0;
      if(ms<at || ms>=at+(c.durationMs??Infinity)) continue;
      const {key,params:p}=c.effect;
      if(key==='state.scalar_counter'){
        if(p.operation==='initialize' && ms===at){level=p.value; speed=p.speed; last=ms;}
        if(p.operation==='linear_speed')speed=7000+Math.floor(5000*Math.min(12000,ms-p.rampOffsetMs)/12000);
        if(p.operation==='step' && ms-last>=2000){
          if(level<=(p.valueThreshold??200))level++;
          last=ms;
        }
      }
      if(key==='cross.fixed_count_flash'){
        const lengths=p.rgbLengths0;
        const index=p.rgbSlaveMasks0.indexOf(1<<(role-1));
        assert.equal(lengths[index],n);
        const first=lengths.slice(0,index).reduce((a,b)=>a+b,0);
        const extra=Object.entries(p).filter(([k])=>k.startsWith('extraOutputMask'))
          .flatMap(([,v])=>v).reduce((a,v)=>a+(v>>>0).toString(2).replaceAll('0','').length,0);
        const total=lengths.reduce((a,b)=>a+b)+extra;
        const interval=Math.floor(60000/speed),slot=Math.floor((ms-at)/interval);
        const ramp=p.totalDurationMs-interval;
        const target=p.minLeds+Math.floor((p.maxLeds-p.minLeds)*Math.min(slot*interval,ramp)/ramp);
        let state=profile^Math.imul(slot,0x9e3779b9),lit=0;
        for(let i=0;i<total;i++){
          state=rng(state);
          if(state%(total-i)<target-lit){
            lit++;
            if(i>=first && i<first+n) emit(i-first,level);
          }
        }
        assert.equal(lit,target);
      }
      if(key==='output.hash_fraction'){
        for(let i=0;i<n;i++) if((rng(0x9e3779b9 ^ role*65537 ^ i)&3)<(p.threshold??4))
          emit(i,parseInt(p.color.slice(1,3),16));
      }
    }
    b.writeUInt32LE(frame+1,clock);
    assert.equal(nc_tick(frame+100,0),0);
    assert.deepEqual(b.subarray(out,out+bytes),expected,'v'+profile+' S'+role+' ms='+ms);
    if(frame%137===0) saved.push([frame,expected]);
    frames++;
  }
  for(const [frame,expected] of saved.reverse()){
    b.writeUInt32LE(frame+1,clock);
    assert.equal(nc_tick(1,0),0);
    assert.deepEqual(b.subarray(out,out+bytes),expected);
  }
}
assert.equal(frames,20400);
b.writeUInt16LE(0,params+2);
assert.notEqual(nc_tick(0,0),0);
console.log('NCE highlight v1/v2 OK',frames);
{
  const {b,out,params,schema,clock,nc_tick}=load('colour_effects',2);
  const dev=JSON.parse(fs.readFileSync(root+'library/master/led/dev.json'));
  const pal=Object.values(dev.effects).find(e=>e.key==='RGB Gradient Dynamic Palette')
    .params.paletteColors.map(s=>Buffer.from(s.slice(1),'hex'));
  const keys=['pixel_n','speed','reverse','step','spacing','offset'];
  for(let j=0;j<2;j++){
    const st=schema+b.readUInt16LE(schema+4+9*j);
    keys.push(b.toString('ascii',st,b.indexOf(0,st)));
  }
  assert.deepEqual(keys.slice(-2),['variant','brightness']);
  for(const setting of [...colours,...colours.slice(0,5).map(p=>({...p,pixel_n:3,brightness:255})),
                       ...colours.slice(0,5).map(p=>({...p,reverse:1,offset:31,speed:130,brightness:255}))]){
    b[params]=8; b[params+1]=1;
    keys.forEach((k,i)=>b.writeUInt16LE(setting[k],params+2+i*2));
    const {pixel_n,speed,reverse,spacing,step,variant,brightness,offset}=setting;
    const n=pixel_n/3;
    for(let t=0;t<256;t++){
      b.writeUInt32LE(t+1,clock);
      assert.equal(nc_tick(0,0),0);
      for(let i=0;i<n;i++){
        const phase=[0,t*speed+i*spacing/Math.max(1,n-1),t*step+i*255/Math.max(1,n-1),
                     t*(1+(speed>>5)),t*step,t*4+i*step][variant];
        const h=(offset+Math.floor(phase))&255;
        const sector=h*6/256, f=sector%1, up=Math.floor(f*255), down=Math.floor((1-f)*255);
        const wheel=[[255,up,0],[down,255,0],[0,255,up],[0,down,255],[up,0,255],[255,0,down]];
        for(let c=0;c<3;c++){
          const a=pal[h>>4][c],z=pal[((h>>4)+1)%16][c];
          const v=variant<4?a+Math.trunc((z-a)*(h%16)/16):wheel[Math.floor(sector)][c];
          assert.equal(b[out+3*(reverse?n-i-1:i)+c],Math.round(v*brightness/255));
        }
      }
    }
  }
  console.log('NCE colour OK');
}
// 來源 C++ 獨立執行，線性調色及亮度換算見 status §7.933。
const digest=require('node:crypto').createHash('sha256');
let samples=0;
for(const {module,frames,values} of cross){
  const {b,out,params,clock,nc_tick}=load(module,2);
  b[params]=8; b[params+1]=1;
  b.writeUInt16LE(values.pixel_n,params+2);
  b.writeUInt16LE(values.role_id,params+14);
  b.writeUInt16LE(values.brightness,params+16);
  for(let i=1;i<=frames;i++){
    b.writeUInt32LE(i,clock);
    assert.equal(nc_tick(i,0),0);
    digest.update(b.subarray(out,out+values.pixel_n));
    samples+=values.pixel_n;
  }
}
assert.equal(samples,6477060);
assert.equal(digest.digest('hex'),'6afa232dba8592f0a3c3e6c7392c1a7e41b6f077d7fef75a4dba881a30e17ba6');
console.log('NCE charge / plasma OK',samples);
{
  const {b,out,params,clock,nc_tick}=load('matrix_effects',4);
  const dev=JSON.parse(fs.readFileSync(root+'library/master/led/dev.json'));
  const pal=Object.values(dev.effects).find(e=>e.key==='RGB Gradient Dynamic Palette')
    .params.paletteColors.map(s=>Buffer.from(s.slice(1),'hex'));
  const scale=v=>Math.round(v*60/255);
  assert.equal(matrices.length,7);
  for(const {variant,size,speed,step} of matrices){
    b[params]=10; b[params+1]=1;
    const vals=[192,speed,0,step,0,0,variant,60,size,0];
    vals.forEach((v,i)=>b.writeUInt16LE(v,params+2+2*i));
    const rain=Array(64).fill(0);
    for(let t=1;t<=256;t++){
      const phase=t&255;
      if(variant===1){
        for(let j=63;j>=0;j--){
          if(rain[j]===255){rain[j]=128; if(j<56)rain[j+8]=255;}
        }
        for(let j=0;j<64;j++)if(rain[j]!==255)rain[j]=rain[j]*192>>8;
        const r=Math.imul(t,0x9e3779b9);
        const column=Math.imul(r^(r>>>16),0x85ebca6b)>>>28;
        if(column<8) rain[column]=255;
      }
      for(let z=0;z<=1;z++){
        b.writeUInt16LE(z,params+20);
        b.writeUInt32LE((t-1)*step+1,clock);
        assert.equal(nc_tick(t,0),0);
        for(let i=0;i<64;i++){
          const x=i%8,y=i>>3;
          let index=-1,level=255;
          if(variant===2){
            const d=Math.floor(Math.hypot(x-3,y-3)),age=(t+6-d)%6;
            if(t>age) index=(51*d+t-age)&255;
            level=200;
            for(let j=0;j<age;j++)level=Math.floor(level*223/255);
          }
          if(variant===3 && [1,2].includes(x%4) && [1,2].includes(y%4))
            index=(((x>>2)*2+(y>>2))*3+(y>>2)*5+phase)&255;
          if(variant===4) index=(((x+y)%8)*16+phase)&255;
          if(variant===5){
            const v=Math.sin((x+y+phase)*size*Math.PI/128);
            if(v>=-.7)index=Math.floor(v*127+128+1e-8);
          }
          if(variant===6){
            const d=Math.abs(y-t%8),base=(t-1)*2&255;
            if(d<size)index=base+Math.floor(d*(255-base)/(size-1));
          }
          for(let c=0;c<3;c++){
            let expected=variant===1 && c===1 ? rain[i] : 0;
            if(index>=0){
              const a=pal[index>>4][c],next=pal[((index>>4)+1)&15][c];
              expected=Math.floor((a+Math.trunc((next-a)*(index%16)/16))*level/255);
            }
            assert.equal(b[out+3*(z && y%2?8*y+7-x:i)+c],scale(expected),'matrix '+variant+' tick '+t);
          }
        }
      }
    }
  }
  console.log('NCE matrix OK');
}
{
  const {b,out,params,clock,nc_tick,schema}=load('vu_effects',5);
  const keys=['pixel_n','speed','reverse','step','spacing','offset'];
  for(let j=0;j<5;j++){
    const st=schema+b.readUInt16LE(schema+4+9*j);
    keys.push(b.toString('ascii',st,b.indexOf(0,st)));
  }
  const signatures=new Set();
  const samples=b.subarray(out,out+192);
  function render(index){
    b.writeUInt32LE(index+1,clock);
    assert.equal(nc_tick(index+1,0),0);
    assert.ok(samples.every(v=>v<=60));
  }
  assert.equal(vu.length,20);
  for(const setting of vu){
    const v=setting.pattern;
    b[params]=keys.length; b[params+1]=1;
    keys.forEach((k,i)=>b.writeUInt16LE(setting[k]??0,params+2+2*i));
    function run(){
      const hash=require('node:crypto').createHash('sha256');
      let peak=0,last=0,max=0;
      for(let t=0;t<500;t++){
        render(t);
        hash.update(samples);
        const j=t%100;
        const half=[2,4,6,15,18].includes(v);
        const width=half?32:64;
        const level=Math.floor(Math.min(j,100-j)*4095/50);
        const lit=Math.round(level*width/4095);
        if(lit>peak){peak=lit;last=t*20;}
        if(!last)last=t*20;
        const period=v===8?70:113;
        while(peak>lit && t*20-last>=period){peak--;last+=period;}
        max=Math.max(max,...samples);
        if(v<=8 || (v>=15 && v<=18)){
          for(let i=0;i<64;i++){
            const pos=half ? v===18 ? Math.min(i,63-i) : i<32 ? 31-i : i-32 : v===17 ? 63-i : i;
            const rgb=samples.subarray(3*i,3*i+3);
            if(peak===pos+1){
              const expected=({5:[0,60,0],6:[0,0,60],7:[60,0,0]})[v]??[60,60,60];
              assert.ok(rgb.equals(Buffer.from(expected)));
            }else if(pos>=lit || v===7)assert.equal(rgb[0]+rgb[1]+rgb[2],0);
            else assert.ok(rgb.some(x=>x>0));
            if(half)assert.ok(rgb.equals(samples.subarray((63-i)*3,(64-i)*3)));
          }
        }
        if(v===19)for(let i=3;i<192;i++)assert.equal(samples[i],samples[i%3]);
      }
      assert.ok(max>0);
      return hash.digest('hex');
    }
    const a=run();
    assert.equal(run(),a);
    signatures.add(a);
    if(v===5){
      b.writeUInt16LE(2048,params+16);
      b.writeUInt16LE(2048,params+20);
      render(0);
      assert.ok(samples.every(x=>x===0));
      b.writeUInt16LE(4095,params+16);
      render(1);
      assert.equal(samples[190],60);
    }
  }
  assert.equal(signatures.size,20);
  console.log('NCE VU OK');
}
{
  const {b,out,params,schema,clock,nc_tick}=load('catalog_effects',8);
  const keys=['pixel_n','speed','reverse','step','spacing','offset'];
  const defaults=[0,1,0,1,0,0];
  for(let i=0;i<8;i++){
    const off=schema+4+i*9;
    const pos=schema+b.readUInt16LE(off);
    keys.push(b.toString('ascii',pos,b.indexOf(0,pos)));
    defaults.push(b.readUInt16LE(off+6));
  }
  b[params]=14;
  for(const v of presets){
    for(const key of Object.keys(v)) assert.ok(keys.includes(key),key);
    keys.forEach((key,i)=>b.writeUInt16LE(v[key]??defaults[i],params+2+2*i));
    const run=()=>{
      const hash=require('node:crypto').createHash('sha256');
      let lit=false;
      for(let f=1;f<=400;f++){
        b.writeUInt32LE(f,clock);
        assert.equal(nc_tick(f,20000),0,'pattern '+v.pattern+' frame '+f);
        const frame=b.subarray(out,out+v.pixel_n);
        for(const x of frame){
          assert.ok(x<=v.brightness);
          if(x) lit=true;
        }
        hash.update(frame);
      }
      assert.equal(lit,v.pattern!==71,'RGB Off 以外須有亮燈 '+v.pattern);
      return hash.digest('hex');
    };
    assert.equal(run(),run(),'重播 '+v.pattern);
  }
  // 舊版逐段積分的 30 款基準。跨過多個週期，核對切換及取整。
  const rhythm=require('node:crypto').createHash('sha256');
  for(const v of presets.filter(v=>v.pattern>=197 && v.pattern<=226).sort((a,b)=>a.pattern-b.pattern)){
    keys.forEach((key,i)=>b.writeUInt16LE(v[key]??defaults[i],params+2+2*i));
    for(let f=1;f<=1500;f++){
      b.writeUInt32LE(f,clock);
      assert.equal(nc_tick(f,20000),0);
      rhythm.update(b.subarray(out,out+v.pixel_n));
    }
  }
  assert.equal(rhythm.digest('hex'),'dfa6f063a98ff3945961104f6cecb44135f9fb830585976f7e55015db243424e');
  for(const id of [0,40,190,239]){
    b.writeUInt16LE(id,params+16);
    assert.notEqual(nc_tick(1,20000),0);
  }
  keys.forEach((key,i)=>b.writeUInt16LE(demo[key]??defaults[i],params+2+2*i));
  const movie=()=>{
    const hash=require('node:crypto').createHash('sha256');
    for(let f=1;f<=1500;f++){
      b.writeUInt32LE(f,clock);
      assert.equal(nc_tick(f,20000),0);
      hash.update(b.subarray(out,out+567));
    }
    return hash.digest('hex');
  };
  const first=movie();
  const hash=require('node:crypto').createHash('sha256');
  for(let f=1;f<=1500;f++){
    b.writeUInt16LE([4,23,17][Math.floor((f-1)/500)],params+16);
    b.writeUInt32LE(f,clock);
    assert.equal(nc_tick(f,20000),0);
    hash.update(b.subarray(out,out+567));
  }
  assert.equal(hash.digest('hex'),first);
  // 每次回到第一幀，獨立核對單一欄位是否有進入分派器。
  const at=b.indexOf('NC_COLOR_CFG_V1')+16;
  assert.ok(at>16);
  const cases=new Map(presets.map(v=>[v.pattern,v]));
  for(const [id,crc,key] of lookups){
    const v=cases.get(id);
    keys.forEach((name,i)=>b.writeUInt16LE(v[name]??defaults[i],params+2+2*i));
    // 在初始化前的記憶體副本寫入測試資料，重播時由 NCE 自動還原。
    const pos=80000+at-12288;
    b.writeUInt32LE(id,pos);
    b.writeUInt32LE(1,pos+4);
    b.writeUInt32LE(crc,pos+8);
    b.writeUInt32LE(1,clock);
    assert.equal(nc_tick(1,20000),0,id+' '+key);
  }
  console.log('NCE catalog OK',presets.length);
}
