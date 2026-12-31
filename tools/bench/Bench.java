import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import kr.voicecloneai.MtNative;
import kr.voicecloneai.core.Prompt;
public class Bench {
    static byte[] b(String s) { return s.getBytes(StandardCharsets.UTF_8); }
    public static void main(String[] a) throws Exception {
        System.load(a[0]);
        long t = System.currentTimeMillis(), h = MtNative.open(b(a[1]), 4, true);
        System.out.println("OUT open " + (System.currentTimeMillis() - t) + "ms");
        for (int f = 2; f < a.length; f++) for (String l : Files.readAllLines(Paths.get(a[f]))) {
            if (l.trim().isEmpty()) continue;
            t = System.currentTimeMillis();
            byte[] r = MtNative.run(h, b(Prompt.head(kr.voicecloneai.core.Phrases.isJapanese(l))), b(l), b(Prompt.tail()));
            System.out.println("OUT " + (System.currentTimeMillis() - t) + "ms | " + l + " | " + (r == null ? "NULL" : Prompt.clean(new String(r, StandardCharsets.UTF_8))));
        }
        MtNative.cancel(true);
        System.out.println("OUT cancel " + (MtNative.run(h, b(Prompt.head()), b("Stop."), b(Prompt.tail())) == null));
        MtNative.cancel(false);
        System.out.println("OUT after " + new String(MtNative.run(h, b(Prompt.head()), b("Stop."), b(Prompt.tail())), StandardCharsets.UTF_8));
        MtNative.close(h);
    }
}
