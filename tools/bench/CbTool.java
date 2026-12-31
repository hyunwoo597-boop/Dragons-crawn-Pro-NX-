import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import kr.voicecloneai.CbNative;
import kr.voicecloneai.core.*;
/** 표준 입력의 명령(탭으로 나눔)대로 Chatterbox를 부린다. V wav 목소리 | S 목소리 글 세기 감정 씨앗 칸수 단계 wav */
public class CbTool {
    public static void main(String[] a) throws Exception {
        System.load(a[0]);
        long h = CbNative.open(a[1].getBytes("UTF-8"), a[2].getBytes("UTF-8"), Integer.parseInt(a[3]), Integer.parseInt(a[4]), Float.parseFloat(a[5]));
        BufferedReader in = new BufferedReader(new InputStreamReader(System.in, StandardCharsets.UTF_8));
        for (String l; (l = in.readLine()) != null; ) {
            String[] c = l.split("\t", -1);
            long t = System.nanoTime();
            try {
                if (c[0].equals("V")) {
                    Wav w = Wav.parse(Files.readAllBytes(Paths.get(c[1])));
                    CbNative.voice(h, w.mono, w.sampleRate, c[2].getBytes("UTF-8"));
                } else if (c[0].equals("M")) {   // M 목소리 말투wav 새목소리
                    Wav w = Wav.parse(Files.readAllBytes(Paths.get(c[2])));
                    CbNative.style(h, c[1].getBytes("UTF-8"), w.mono, w.sampleRate, c[3].getBytes("UTF-8"));
                } else if (c[0].equals("C")) {   // C 목소리 wav 새wav
                    Wav w = Wav.parse(Files.readAllBytes(Paths.get(c[2])));
                    Files.write(Paths.get(c[3]), Wav.write(CbNative.convert(h, c[1].getBytes("UTF-8"), w.mono, w.sampleRate), 24000, 16, 1, false));
                } else {
                    float[] y = CbNative.speak(h, c[1].getBytes("UTF-8"), c[2].getBytes("UTF-8"), Float.parseFloat(c[3]), Float.parseFloat(c[4]),
                            Long.parseLong(c[5]), Integer.parseInt(c[6]));
                    Files.write(Paths.get(c[7]), Wav.write(y, 24000, 16, 1, false));
                }
                String m = "";
                for (String s : Files.readAllLines(Paths.get("/proc/self/status"))) if (s.startsWith("VmHWM")) m = s.replaceAll("\\D", "");
                System.out.println("ok " + (System.nanoTime() - t) / 1000000 + " " + m);
            } catch (Exception e) { System.out.println("err " + e); }
        }
        CbNative.close(h);
    }
}
// 마지막으로 잰 설정: 3단계, 원본 10초
