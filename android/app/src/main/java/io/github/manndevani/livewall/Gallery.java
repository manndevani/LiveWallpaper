package io.github.manndevani.livewall;

import android.net.Uri;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.math.BigInteger;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.nio.file.StandardCopyOption;
import java.security.AlgorithmParameters;
import java.security.GeneralSecurityException;
import java.security.KeyFactory;
import java.security.MessageDigest;
import java.security.PublicKey;
import java.security.Signature;
import java.security.spec.ECGenParameterSpec;
import java.security.spec.ECParameterSpec;
import java.security.spec.ECPoint;
import java.security.spec.ECPublicKeySpec;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;

/**
 * The community gallery (https://github.com/manndevani/livewall-gallery), by the same rules as
 * linux/gallery.c and src/gallery.c: only wallpapers in the maintainer's signed list are shown,
 * every file is checked against the SHA-256 in that list before it is used, and it is saved under a
 * name livewall makes itself. Every call waits for the network.
 */
final class Gallery {
    static final String SHARE = "https://github.com/manndevani/livewall-gallery/blob/main/SHARING.md";
    private static final String REPORT = "https://github.com/manndevani/livewall-gallery/issues/new";
    private static final String SITE = "https://manndevani.github.io/livewall-gallery/";
    /** The keys whose signature on signed.txt is accepted: a public P-256 point, x then y. */
    private static final String[] KEYS = {
        "425d0a3029245532a38069e6227212f1d2fbec94e79ba998063ea6a94186ced4"
        + "339f9f98eeaf86e122943d861c15ecd645c3b902187fdb6f7fe830d8b44437cb",
    };
    private static final int LIST_MAX = 1 << 20, SIGNED_MAX = 64 << 10, PREVIEW_MAX = 8 << 20, FILE_MAX = 60 << 20, ITEMS_MAX = 64;
    private static final String HEAD = "livewall gallery 1\nseq ";
    private static final List<String> ENDINGS = Arrays.asList(".hlsl", ".mp4", ".gif", ".png", ".jpg");

    static final class Item {
        String id, name, author, ending, sha, previewSha;
        int likes;
    }

    /** The list doesn't carry the right signature, or is an old one. */
    static final class Untrusted extends IOException {}

    private final File folder, cache;

    /** folder: what is kept; cache: the preview pictures. */
    Gallery(File folder, File cache) {
        this.folder = folder;
        this.cache = cache;
    }

    /** What the gallery has, most liked first. */
    List<Item> list() throws IOException {
        byte[] index = get("index.json", LIST_MAX);
        Set<String> signed = signedNow();
        ArrayList<Item> out = new ArrayList<>();
        try {
            JSONArray all = new JSONObject(new String(index, StandardCharsets.UTF_8)).getJSONArray("wallpapers");
            for (int i = 0; i < all.length() && out.size() < ITEMS_MAX; i++) {
                Item it = item(all.getJSONObject(i));
                if (it != null && signed.contains(it.id + " " + it.sha + " " + it.previewSha)) out.add(it);
            }
        } catch (JSONException e) {
            throw new IOException(e);
        }
        out.sort((a, b) -> Integer.compare(b.likes, a.likes)); // equal ones keep the list's order
        return out;
    }

    /** The page that tells the maintainer about a wallpaper. The user sees it all there and sends it themselves. */
    static Uri report(Item it, String what) {
        return Uri.parse(REPORT).buildUpon().appendQueryParameter("title", "Report: " + it.name)
            .appendQueryParameter("body", what + "\n\n\n\n---\n" + it.id + " by " + it.author + "\n").build();
    }

    /* What the user doesn't want to see: wallpapers ("id ...") and people ("by ..."), a line each. */

    Set<String> hidden() {
        try {
            return new LinkedHashSet<>(java.nio.file.Files.readAllLines(hiddenFile().toPath()));
        } catch (IOException e) {
            return new LinkedHashSet<>(); // nothing yet
        }
    }

    void hide(Set<String> all) throws IOException {
        write(hiddenFile(), String.join("\n", all).getBytes(StandardCharsets.UTF_8));
    }

    private File hiddenFile() {
        return new File(folder, "hidden.txt");
    }

    static String line(Item it) {
        return "id " + it.id;
    }

    static String lineOfAuthor(Item it) {
        return "by " + it.author.replaceAll("\\s+", " ");
    }

    /** The checked picture. */
    File preview(Item it) throws IOException {
        return fetch("w/" + it.id + "/preview.png", it.previewSha, new File(cache, it.id + ".png"), PREVIEW_MAX);
    }

    /** Where the wallpaper is once it is here. The library shows the file's name: plain, safe characters of its own. */
    File place(Item it) {
        String n = it.name.replaceAll("[^A-Za-z0-9 '-]", "").replaceAll(" +", " ").trim();
        if (n.length() > 40) n = n.substring(0, 40).trim();
        return new File(new File(folder, it.id), (n.isEmpty() ? it.id : n) + it.ending);
    }

    File install(Item it) throws IOException {
        return fetch("w/" + it.id + "/wallpaper" + it.ending, it.sha, place(it), FILE_MAX);
    }

    /* ---- the list ---- */

    /** One wallpaper, or null if it breaks a rule: a proper id, files exactly where the gallery puts them, a sensible size. */
    private static Item item(JSONObject o) {
        Item it = new Item();
        it.id = o.optString("id");
        it.name = o.optString("name");
        it.author = o.optString("author");
        it.sha = o.optString("sha256");
        it.previewSha = o.optString("preview_sha256");
        it.likes = o.optInt("likes");
        long size = o.optLong("size");
        String base = "w/" + it.id + "/", file = o.optString("file");
        if (!isId(it.id) || it.name.isEmpty() || !isHex(it.sha, 64) || !isHex(it.previewSha, 64) || size <= 0 || size > FILE_MAX
                || !o.optString("preview").equals(base + "preview.png") || !file.startsWith(base + "wallpaper")) return null;
        it.ending = file.substring((base + "wallpaper").length());
        return ENDINGS.contains(it.ending) ? it : null;
    }

    /**
     * The lines of the signed list. A list older than the last one this phone accepted is refused, so
     * one that still had a wallpaper the maintainer has since taken off can't be served again.
     */
    private Set<String> signedNow() throws IOException {
        byte[] text = get("signed.txt", SIGNED_MAX);
        File kept = new File(folder, "signed.txt");
        Signed now = signed(text, true), before = null;
        try {
            before = signed(java.nio.file.Files.readAllBytes(kept.toPath()), false);
        } catch (IOException e) {
            // the first time
        }
        if (before != null && now.number < before.number) throw new Untrusted();
        write(kept, text);
        return now.lines;
    }

    static final class Signed {
        int number;
        final Set<String> lines = new HashSet<>();
    }

    /**
     * livewall gallery 1
     * seq &lt;n&gt;                            raised at every signing
     * &lt;id&gt; &lt;sha256&gt; &lt;preview sha256&gt;   one line per wallpaper
     * sig &lt;128 hex&gt;                    ECDSA P-256 over the SHA-256 of all above
     */
    static Signed signed(byte[] text, boolean verify) throws Untrusted {
        String t = new String(text, StandardCharsets.ISO_8859_1);
        int end = t.length() - 133; // "sig " hex "\n"
        if (end < HEAD.length() + 2 || !t.startsWith(HEAD) || !t.startsWith("\nsig ", end - 1) || !t.endsWith("\n")) throw new Untrusted();
        String sig = t.substring(end + 4, end + 132);
        if (!isHex(sig, 128) || (verify && !verify(Arrays.copyOf(text, end), sig))) throw new Untrusted();
        String[] lines = t.substring(HEAD.length(), end).split("\n", -1); // the last is what follows the last \n: empty
        Signed s = new Signed();
        if (!lines[0].matches("[0-9]{1,9}") || !lines[lines.length - 1].isEmpty()) throw new Untrusted();
        s.number = Integer.parseInt(lines[0]);
        for (int i = 1; i < lines.length - 1; i++) {
            String[] w = lines[i].split(" ", -1);
            if (w.length != 3 || !isId(w[0]) || !isHex(w[1], 64) || !isHex(w[2], 64)) throw new Untrusted();
            s.lines.add(lines[i]);
        }
        return s;
    }

    private static boolean verify(byte[] text, String sig) {
        try {
            AlgorithmParameters p = AlgorithmParameters.getInstance("EC");
            p.init(new ECGenParameterSpec("secp256r1"));
            ECParameterSpec curve = p.getParameterSpec(ECParameterSpec.class);
            for (String k : KEYS) {
                ECPoint at = new ECPoint(new BigInteger(k.substring(0, 64), 16), new BigInteger(k.substring(64), 16));
                PublicKey key = KeyFactory.getInstance("EC").generatePublic(new ECPublicKeySpec(at, curve));
                Signature s = Signature.getInstance("SHA256withECDSA");
                s.initVerify(key);
                s.update(text);
                if (s.verify(der(sig))) return true;
            }
        } catch (GeneralSecurityException e) {
            // not a signature
        }
        return false;
    }

    /** The two numbers of a signature, packed as Java wants them (ASN.1). */
    private static byte[] der(String sig) {
        byte[] r = new BigInteger(sig.substring(0, 64), 16).toByteArray(), s = new BigInteger(sig.substring(64), 16).toByteArray();
        ByteArrayOutputStream o = new ByteArrayOutputStream();
        o.write(0x30);
        o.write(r.length + s.length + 4); // at most 70: one byte
        for (byte[] n : new byte[][] {r, s}) {
            o.write(2);
            o.write(n.length);
            o.write(n, 0, n.length);
        }
        return o.toByteArray();
    }

    private static boolean isId(String s) {
        return s.matches("[a-z0-9][a-z0-9-]{1,38}[a-z0-9]");
    }

    private static boolean isHex(String s, int n) {
        return s.length() == n && s.matches("[0-9a-f]+");
    }

    /* ---- files ---- */

    private static File fetch(String from, String sha, File to, int max) throws IOException {
        if (to.length() > 0 && to.length() <= max && sha(java.nio.file.Files.readAllBytes(to.toPath())).equals(sha)) return to;
        byte[] body = get(from, max);
        if (!sha(body).equals(sha)) throw new Untrusted();
        write(to, body);
        return to;
    }

    /** Beside it first, so there is never half a file. */
    static void write(File to, byte[] body) throws IOException {
        File part = new File(to.getPath() + ".part");
        to.getParentFile().mkdirs();
        try (FileOutputStream f = new FileOutputStream(part)) {
            f.write(body);
        }
        java.nio.file.Files.move(part.toPath(), to.toPath(), StandardCopyOption.REPLACE_EXISTING);
    }

    private static String sha(byte[] b) {
        try {
            byte[] h = MessageDigest.getInstance("SHA-256").digest(b);
            StringBuilder s = new StringBuilder();
            for (byte x : h) s.append(Character.forDigit(x >> 4 & 15, 16)).append(Character.forDigit(x & 15, 16));
            return s.toString();
        } catch (GeneralSecurityException e) {
            throw new IllegalStateException(e); // every Android has it
        }
    }

    private static byte[] get(String from, int max) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(SITE + from).openConnection();
        c.setConnectTimeout(15_000);
        c.setReadTimeout(20_000);
        c.setInstanceFollowRedirects(false);
        c.setRequestProperty("User-Agent", "livewall");
        try {
            if (c.getResponseCode() != 200) throw new IOException(from + ": " + c.getResponseCode());
            ByteArrayOutputStream o = new ByteArrayOutputStream(Math.max(4096, Math.min(c.getContentLength(), max)));
            byte[] part = new byte[16384];
            try (InputStream in = c.getInputStream()) {
                for (int n; (n = in.read(part)) > 0; ) {
                    if (o.size() + n > max) throw new IOException(from + " is too large");
                    o.write(part, 0, n);
                }
            }
            return o.toByteArray();
        } finally {
            c.disconnect();
        }
    }
}
