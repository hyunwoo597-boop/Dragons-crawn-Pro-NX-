import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import kr.voicecloneai.HqNative;
import kr.voicecloneai.core.*;
/** 고품질 엔진을 단계별로 돌리며 시간과 메모리를 잰다. 인자: 라이브러리, talker, codec, 영어 wav, 결과 폴더 */
public class HqBench {
    static byte[] b(String s) { return s.getBytes(StandardCharsets.UTF_8); }
    static long t0;
    static void say(String what) throws Exception {
        String m = ""; for (String l : Files.readAllLines(Paths.get("/proc/self/status"))) if (l.startsWith("VmHWM") || l.startsWith("RssAnon")) m += " " + l.replaceAll("\\s+", " ");
        System.out.println("OUT " + what + " " + (System.currentTimeMillis() - t0) + "ms" + m); t0 = System.currentTimeMillis();
    }
    public static void main(String[] a) throws Exception {
        System.load(a[0]); t0 = System.currentTimeMillis();
        long h = HqNative.open(b(a[1]), b(a[2])); say("모델 열기");
        Wav w = Wav.parse(Files.readAllBytes(Paths.get(a[3])));
        float[] one = Dsp.resample(Dsp.resample(w.mono, w.sampleRate, 11000), 11000, 24000), two = Arrays.copyOf(one, one.length * 2 + 12000);
        System.arraycopy(one, 0, two, one.length, one.length);
        String said = "And so, my fellow Americans, ask not what your country can do for you, ask what you can do for your country. ";
        int[] v1 = HqNative.extract(h, Arrays.copyOf(one, 7 * 24000), true); say("7초 음색만 " + v1[0] + "/" + v1[2]);
        int[] v = HqNative.extract(h, two, false); say("22초 분석 " + v[2] + "칸");
        HqNative.close(h); say("닫기"); h = HqNative.open(b(a[1]), b(a[2])); say("다시 열기");
        String[] t = {"어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다.", "멈춰라! 거기 누구냐?"};
        for (int i = 0; i < t.length; i++) {
            float[] y = HqNative.speak(h, v, b(said + said), b(t[i]), 0, 250); say("말하기 " + y.length / 24000.0 + "초");
            Files.write(Paths.get(a[4], "o" + i + ".wav"), Wav.write(y, 24000, 16, 1, false));
        }
        HqNative.close(h);
    }
}
