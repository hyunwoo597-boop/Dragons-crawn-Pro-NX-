import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.Arrays;
import kr.voicecloneai.CvNative;
import kr.voicecloneai.core.*;

/** 감정 연기 엔진을 앱과 같은 함수로 돌려 본다. 인자: 라이브러리 모델 분석1 분석2 견본.wav */
public class CvTool {
    static byte[] u(String s) { return s.getBytes(StandardCharsets.UTF_8); }

    public static void main(String[] a) throws Exception {
        System.load(Paths.get(a[0]).toAbsolutePath().toString());
        Wav w = Wav.parse(Files.readAllBytes(Paths.get(a[4])));
        String t = "어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다.";
        long h = 0;
        for (double sec : new double[]{3, 5, 11}) {
            float[] x = Arrays.copyOf(w.mono, Math.min(w.mono.length, (int) (sec * w.sampleRate)));
            long b = System.nanoTime();
            CvNative.voice(u(a[2]), u(a[3]), Dsp.resample(x, w.sampleRate, 16000), Dsp.resample(x, w.sampleRate, 24000), u("And so, my fellow Americans."), u("v" + sec));
            System.out.printf("OUT 목소리 뽑기 %.0f초 녹음 %.1f초 걸림%n", sec, (System.nanoTime() - b) / 1e9);
            b = System.nanoTime();
            if (h == 0) h = CvNative.open(u(a[1]), 4, 5);
            System.out.printf("OUT 열기 %.1f초%n", (System.nanoTime() - b) / 1e9);
            for (String how : new String[]{"", "Shout in furious anger."}) {
                b = System.nanoTime();
                float[] y = CvNative.speak(h, u("v" + sec), u(t), u(how), 1);
                System.out.printf("OUT 녹음 %.0f초 [%s] 소리 %.1f초 걸림 %.1f초 크기 %.3f%n", sec, how, y.length / 24000.0, (System.nanoTime() - b) / 1e9, Dsp.peak(y));
            }
        }
        final Thread s = new Thread(() -> { try { Thread.sleep(4000); } catch (InterruptedException e) { return; } CvNative.cancel(true); });
        s.start();
        long b = System.nanoTime();
        float[] y = CvNative.speak(h, u("v5.0"), u(t + " " + t), u(""), 2);
        System.out.printf("OUT 4초 뒤 취소 → %.1f초에 멈춤, 결과 %s%n", (System.nanoTime() - b) / 1e9, y == null ? "없음(맞음)" : "있음(틀림)");
        CvNative.cancel(false);
        float[] p = CvNative.speak(h, u("v5.0"), u(t), u("Speak angrily."), 3), q = CvNative.speak(h, u("v5.0"), u(t), u("Speak angrily."), 3);
        System.out.println("OUT 취소 뒤 다시 만들기 " + p.length + ", 같은 씨앗이면 같은 소리 " + Arrays.equals(p, q));
        String bad = "";
        try { CvNative.open(u("없는 파일"), 4, 5); } catch (java.io.IOException e) { bad = e.getMessage(); }
        System.out.println("OUT 틀린 모델: " + bad);
        CvNative.close(h);
    }
}
