import java.io.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import kr.voicecloneai.HqNative;
import kr.voicecloneai.core.*;
/** 표준 입력의 명령(탭으로 나눔)대로 고품질 엔진을 부린다. X wav 목소리 음색만(0/1) | S 목소리 들려준글 문장 씨앗 칸수 wav */
public class HqTool {
    public static void main(String[] a) throws Exception {
        System.load(a[0]);
        long h = HqNative.open(a[1].getBytes("UTF-8"), a[2].getBytes("UTF-8"));
        BufferedReader in = new BufferedReader(new InputStreamReader(System.in, StandardCharsets.UTF_8));
        for (String l; (l = in.readLine()) != null; ) {
            String[] c = l.split("\t", -1);
            try {
                if (c[0].equals("X")) {
                    Wav w = Wav.parse(Files.readAllBytes(Paths.get(c[1])));
                    int[] v = HqNative.extract(h, Dsp.resample(w.mono, w.sampleRate, 24000), c[3].equals("1"));
                    ByteBuffer b = ByteBuffer.allocate(v.length * 4).order(ByteOrder.LITTLE_ENDIAN); b.asIntBuffer().put(v);
                    Files.write(Paths.get(c[2]), b.array());
                } else {
                    IntBuffer i = ByteBuffer.wrap(Files.readAllBytes(Paths.get(c[1]))).order(ByteOrder.LITTLE_ENDIAN).asIntBuffer();
                    int[] v = new int[i.remaining()]; i.get(v);
                    float[] y = HqNative.speak(h, v, c[2].getBytes("UTF-8"), c[3].getBytes("UTF-8"), Long.parseLong(c[4]), Integer.parseInt(c[5]));
                    Files.write(Paths.get(c[6]), Wav.write(y, 24000, 16, 1, false));
                }
                System.out.println("ok");
            } catch (Exception e) { System.out.println("err " + e); }
        }
    }
}
