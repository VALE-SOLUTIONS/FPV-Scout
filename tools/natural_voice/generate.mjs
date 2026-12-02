import { KokoroTTS } from 'kokoro-js';
import { env } from '@huggingface/transformers';
import fs from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const here=path.dirname(fileURLToPath(import.meta.url));
env.cacheDir=path.join(here,'.cache');
const target=path.resolve(process.argv[2]??path.join(here,'../../espsoup/main/scout_dual/voice_assets'));
const preview=path.resolve(process.argv[3]??path.join(here,'preview'));
await fs.mkdir(target,{recursive:true});await fs.mkdir(preview,{recursive:true});
console.log('Loading local Kokoro q8 model...');
const tts=await KokoroTTS.from_pretrained('onnx-community/Kokoro-82M-v1.0-ONNX',{
 dtype:'q8',device:'cpu',progress_callback:p=>{if(p.status==='done')console.log('Loaded',p.file);}
});
const clips={test:'Warning. Voice alert test.',low:'Warning. Battery low.',critical:'Warning. Battery critical.',link:'Warning. C five link lost.',analog:'Analog video signal detected.',digital:'Digital radio activity.',control:'Control link activity.',remote:'Remote identification received.'};
const metadata={engine:'Kokoro-82M-v1.0-ONNX',voice:'af_heart',sample_rate:24000,format:'PCM16LE mono',clips:{}};
for(const [name,text] of Object.entries(clips)){
 const audio=await tts.generate(text,{voice:'af_heart',speed:1.0});
 if(audio.sampling_rate!==24000 || !(audio.audio instanceof Float32Array))throw new Error('Unexpected audio format');
 let peak=0;for(const x of audio.audio)peak=Math.max(peak,Math.abs(x));
 if(peak<.001)throw new Error(`Silent audio: ${name}`);
 const gain=Math.min(.88/peak,1.25),pcm=Buffer.alloc(audio.audio.length*2);
 for(let i=0;i<audio.audio.length;i++)pcm.writeInt16LE(Math.max(-32768,Math.min(32767,Math.round(audio.audio[i]*gain*32767))),i*2);
 await fs.writeFile(path.join(target,`${name}.pcm`),pcm);
 await audio.save(path.join(preview,`${name}.wav`));
 metadata.clips[name]={text,samples:audio.audio.length,peak,gain};
 console.log(name,`${(audio.audio.length/24000).toFixed(2)} s`);
}
await fs.writeFile(path.join(preview,'manifest.json'),JSON.stringify(metadata,null,2));
console.log('Generated all neural voice assets.');
