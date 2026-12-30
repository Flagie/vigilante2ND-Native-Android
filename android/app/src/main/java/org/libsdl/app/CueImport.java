package org.libsdl.app;

import java.util.ArrayList;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Baca .cue: daftar file yang disebut, lalu tulis ulang dengan nama pendek di dalam aplikasi. */
final class CueImport {
    private static final Pattern FILE = Pattern.compile(
            "^(\\s*FILE\\s+)(?:\"([^\"]*)\"|(\\S+))(\\s+\\S+\\s*)$", Pattern.CASE_INSENSITIVE);

    /** Nama file asli, urut sesuai .cue. */
    final List<String> sources = new ArrayList<>();
    /** Isi .cue baru: file pertama game.bin, berikutnya track02.bin dan seterusnya. */
    final String text;

    CueImport(String cue) {
        StringBuilder out = new StringBuilder();
        for (String line : cue.replace("\uFEFF", "").split("\r?\n")) {
            Matcher m = FILE.matcher(line);
            if (m.matches()) {
                String name = m.group(2) != null ? m.group(2) : m.group(3);
                name = name.substring(Math.max(name.lastIndexOf('/'), name.lastIndexOf('\\')) + 1);
                sources.add(name);
                line = m.group(1) + '"' + target(sources.size() - 1) + '"' + m.group(4);
            }
            out.append(line).append('\n');
        }
        text = out.toString();
    }

    static String target(int i) {
        return i == 0 ? "game.bin" : String.format(java.util.Locale.ROOT, "track%02d.bin", i + 1);
    }
}
