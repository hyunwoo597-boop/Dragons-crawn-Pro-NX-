import java.io.*;
import java.nio.file.*;
import kr.voicecloneai.HqNative;
import kr.voicecloneai.core.Wav;
/** 감정 시험 도구. 인자: 라이브러리, talker, codec. 표준 입력 한 줄: 목소리 TAB 지시 TAB 글 TAB 씨앗 TAB 칸 TAB 결과 */
public class EmoTool {
    public static void main(String[] a) throws Exception {
        System.load(a[0]);
        long h = HqNative.open(a[1].getBytes("UTF-8"), a[2].getBytes("UTF-8"));
        BufferedReader in = new BufferedReader(new InputStreamReader(System.in, "UTF-8"));
        for (String l; (l = in.readLine()) != null; ) {
            String[] c = l.split("\t", -1);
            long t = System.currentTimeMillis();
            try {
                float[] y = HqNative.act(h, c[0].getBytes("UTF-8"), c[1].getBytes("UTF-8"), c[2].getBytes("UTF-8"), Long.parseLong(c[3]), Integer.parseInt(c[4]));
                Files.write(Paths.get(c[5]), Wav.write(y, 24000, 16, 1, false));
                String m = "";
                File st = new File("/proc/self/status");
                for (String s : Files.readAllLines(st.toPath())) if (s.startsWith("VmHWM") || s.startsWith("RssAnon")) m += " " + s.replaceAll("\\s+", " ");
                System.out.println("ok " + (System.currentTimeMillis() - t) + " " + y.length / 24000.0 + m);
            } catch (Exception e) {
                System.out.println("bad " + e);
            }
        }
        HqNative.close(h);
    }
}
