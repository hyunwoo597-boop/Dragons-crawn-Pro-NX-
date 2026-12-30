import sys, whisper
m = whisper.load_model('small')
for f in sys.argv[1:]: print('OUT 들린 말:', m.transcribe(f, language='ko')['text'])
