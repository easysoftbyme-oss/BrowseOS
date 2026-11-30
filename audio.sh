python3 - <<'PY'
import math
import wave
import struct

rate = 44100
duration = 3

with wave.open("/tmp/browseos-audio-test.wav", "wb") as f:
    f.setnchannels(2)
    f.setsampwidth(2)
    f.setframerate(rate)

    samples = bytearray()

    for i in range(rate * duration):
        value = int(18000 * math.sin(2 * math.pi * 440 * i / rate))
        samples.extend(struct.pack("<hh", value, value))

    f.writeframes(samples)

print("Test sesi oluşturuldu.")
PY

paplay --verbose /tmp/browseos-audio-test.wav
echo "Çıkış kodu: $?"