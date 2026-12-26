// 離線匯出前，用實際模式與 50 fps 時鐘核對 NCE 有讀取指定參數。
const fs = require('node:fs');
const {createHash} = require('node:crypto');
const packed = fs.readFileSync(0);
const wasm = new WebAssembly.Module(packed.subarray(packed.readUInt32LE(12)));
const {memory,nc_tick,nc_init,nc_declare,nc_bind} = new WebAssembly.Instance(wasm).exports;
const b = Buffer.from(memory.buffer);
if (nc_declare() !== 4) throw Error('NCE ABI');
let end = 160;
const [out,params,schema,clock] = [1,65535,65534,65533].map((id,i)=>{
  const row = 32+i*16;
  if (b.readUInt16LE(row+2)!==id) throw Error('NCE region');
  const pos = (end+15)&~15;
  end = pos+b.readUInt32LE(row+4);
  b.writeUInt32LE(pos,row+8);
  return pos;
});
if (nc_bind() || nc_init() || b.readUInt16LE(schema)!==8) throw Error('NCE init');
const v = JSON.parse(process.argv[2]);
const fields = [v.pixel_n,v.speed,0,1,0,0,v.brightness,v.pattern,v.intensity,v.palette,255,32768,v.direction,v.width];
b[params] = fields.length;
fields.forEach((x,i)=>b.writeUInt16LE(x,params+2+2*i));
const hash = createHash('sha256');
for (let frame=1;frame<=400;frame++) {
  b.writeUInt32LE(frame,clock);
  const rc = nc_tick(frame,20000);
  if (rc) throw Error('NCE frame '+frame+' rc='+rc+(rc===6?' 未讀取所有指定參數':''));
  hash.update(b.subarray(out,out+v.pixel_n));
}
console.log(hash.digest('hex'));
