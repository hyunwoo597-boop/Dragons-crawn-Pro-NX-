import sys, wave
import numpy as np, whisper
m = whisper.load_model('small')
for f in sys.argv[1:]:
    w = wave.open(f); x = np.frombuffer(w.readframes(w.getnframes()), '<i2').astype(np.float32) / 32768
    y = np.interp(np.arange(0, len(x), 1.5), np.arange(len(x)), x).astype(np.float32)   # 24kHz -> 16kHz
    print('OUT 들린 말:', m.transcribe(y, language='ko')['text'])
