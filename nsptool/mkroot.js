// 최신 한글 패치를 적용한 롬으로 만든 본편의 맨 위 해시 묶음 (업데이트가 본편을 확인하는 값). 롬 내용은 담지 않는다: node mkroot.js 롬
const N = require('./nsp.js'), fs = require('fs'); N.rootOf([['rom.z64', new Uint8Array(fs.readFileSync(process.argv[2]))]]).then(r => { fs.writeFileSync('root.json', JSON.stringify(r)); console.log(r); });
