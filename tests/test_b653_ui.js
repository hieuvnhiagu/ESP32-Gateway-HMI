const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path'),vm=require('node:vm');
const html=fs.readFileSync(path.join(__dirname,'../COM4_B65/include/Web58Page.h'),'utf8');
const js=html.split('<script>')[1].split('</script>')[0];
const nodes={largeFile:{files:[]},largeInfo:{style:{}},fileFit:{},largeSend:{}};
const ctx=vm.createContext({nodes,assert,$:id=>nodes[id]});
vm.runInContext(`let space=null,spaceAt=0,sending=false,fsBusy=false,spaceBusy=false;\n${js.slice(js.indexOf('const exact='),js.indexOf('async function refreshStorage'))}\n`+`
const sample={ok:true,code:'STORAGE65',totalBytes:200000000,usedBytes:100000000,freeBytes:100000000,availableBytes:90000000,reserveBytes:16777216,transportMaxBytes:2147483647,maxFileBytes:73000000,storedBytes:0,fileCount:0,maxCount:128,countOk:true};
assert(validSpace(sample));assert(!validSpace({...sample,maxFileBytes:999999999}));assert(!validSpace({...sample,availableBytes:null}));
nodes.largeFile.files=[{size:9000000,name:'large.bin'}];updateLarge();assert(nodes.largeSend.disabled);assert(nodes.largeInfo.textContent.includes('Chưa có dung lượng'));
space=sample;spaceAt=Date.now();updateLarge();assert(!nodes.largeSend.disabled);assert(nodes.largeInfo.textContent.includes('Đủ dung lượng'));
nodes.largeFile.files[0].size=73000000;updateLarge();assert(!nodes.largeSend.disabled);assert.equal(nodes.fileFit.value,100);
nodes.largeFile.files[0].size++;updateLarge();assert(nodes.largeSend.disabled);assert(nodes.largeInfo.textContent.includes('Vượt'));
nodes.largeFile.files[0].size=0;updateLarge();assert(nodes.largeSend.disabled);
nodes.largeFile.files[0]={size:1,name:'../x'};updateLarge();assert(nodes.largeSend.disabled);
nodes.largeFile.files[0]={size:1,name:'ok.bin'};spaceAt=Date.now()-16000;updateLarge();assert(nodes.largeSend.disabled);
spaceAt=Date.now();space={...sample,countOk:false,maxFileBytes:0};updateLarge();assert(nodes.largeSend.disabled);assert(nodes.largeInfo.textContent.includes('giới hạn số file'));
space=sample;spaceBusy=true;updateLarge();assert(nodes.largeSend.disabled);
`,ctx);
console.log('PASS: JS capacity validation, no sample, >8 MiB, exact boundary, +1 byte, empty/unsafe name, stale data, full count, busy');
