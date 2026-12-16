// Picture comparison for tools/scenetest: plain formulas, no judgement.
//   MAE   mean of |a - b| over every pixel and the R, G, B channels (0..255)
//   RMSE  square root of the mean of (a - b)^2 over the same (0..255)
//   PSNR  20 * log10(255 / RMSE), in dB (infinite when the pictures are equal)
//   SSIM  mean structural similarity of the luma (Y = 0.299 R + 0.587 G + 0.114 B), Wang et al. 2004:
//         11 x 11 Gaussian window with sigma 1.5, C1 = (0.01 * 255)^2, C2 = (0.03 * 255)^2,
//         over the pixels whose whole window lies inside the picture
//   Over10  share of pixels whose largest channel difference is above 10
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

public static class SceneMetrics
{
    public class Result { public double Mae, Rmse, Psnr, Ssim, Over10; public int Width, Height; }

    static byte[] Pixels(Bitmap b, out int stride)
    {
        var d = b.LockBits(new Rectangle(0, 0, b.Width, b.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        stride = d.Stride;
        var a = new byte[stride * b.Height];
        Marshal.Copy(d.Scan0, a, 0, a.Length);
        b.UnlockBits(d);
        return a;
    }

    static double[] Kernel()
    {
        var k = new double[11];
        double s = 0;
        for (int i = 0; i < 11; i++) { k[i] = Math.Exp(-(i - 5) * (i - 5) / (2 * 1.5 * 1.5)); s += k[i]; }
        for (int i = 0; i < 11; i++) k[i] /= s;
        return k;
    }

    // Gaussian-weighted mean over each 11 x 11 window that fits inside the picture.
    static double[] Blur(double[] v, int w, int h, double[] k)
    {
        int ow = w - 10, oh = h - 10;
        var t = new double[ow * h];
        for (int y = 0; y < h; y++)
            for (int x = 0; x < ow; x++) {
                double s = 0;
                for (int i = 0; i < 11; i++) s += k[i] * v[y * w + x + i];
                t[y * ow + x] = s;
            }
        var o = new double[ow * oh];
        for (int y = 0; y < oh; y++)
            for (int x = 0; x < ow; x++) {
                double s = 0;
                for (int i = 0; i < 11; i++) s += k[i] * t[(y + i) * ow + x];
                o[y * ow + x] = s;
            }
        return o;
    }

    public static Result Compare(string pathA, string pathB)
    {
        using (var A = new Bitmap(pathA))
        using (var B = new Bitmap(pathB)) {
            if (A.Width != B.Width || A.Height != B.Height)
                throw new Exception(String.Format("sizes differ: {0}x{1} and {2}x{3}", A.Width, A.Height, B.Width, B.Height));
            int w = A.Width, h = A.Height, sa, sb;
            var a = Pixels(A, out sa);
            var b = Pixels(B, out sb);
            double abs = 0, sq = 0; long over = 0;
            var ya = new double[w * h]; var yb = new double[w * h];
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    int ia = y * sa + x * 4, ib = y * sb + x * 4, most = 0;
                    for (int c = 0; c < 3; c++) {
                        int d = a[ia + c] - b[ib + c];
                        abs += Math.Abs(d); sq += d * d;
                        if (Math.Abs(d) > most) most = Math.Abs(d);
                    }
                    if (most > 10) over++;
                    // Bitmap bytes are B, G, R.
                    ya[y * w + x] = 0.299 * a[ia + 2] + 0.587 * a[ia + 1] + 0.114 * a[ia];
                    yb[y * w + x] = 0.299 * b[ib + 2] + 0.587 * b[ib + 1] + 0.114 * b[ib];
                }
            double n = (double)w * h;
            var r = new Result { Width = w, Height = h };
            r.Mae = abs / (n * 3);
            r.Rmse = Math.Sqrt(sq / (n * 3));
            r.Psnr = r.Rmse > 0 ? 20 * Math.Log10(255 / r.Rmse) : double.PositiveInfinity;
            r.Over10 = over / n;

            var k = Kernel();
            var aa = new double[w * h]; var bb = new double[w * h]; var ab = new double[w * h];
            for (int i = 0; i < w * h; i++) { aa[i] = ya[i] * ya[i]; bb[i] = yb[i] * yb[i]; ab[i] = ya[i] * yb[i]; }
            double[] ma = Blur(ya, w, h, k), mb = Blur(yb, w, h, k), saa = Blur(aa, w, h, k), sbb = Blur(bb, w, h, k), sab = Blur(ab, w, h, k);
            double c1 = Math.Pow(0.01 * 255, 2), c2 = Math.Pow(0.03 * 255, 2), total = 0;
            for (int i = 0; i < ma.Length; i++) {
                double va = saa[i] - ma[i] * ma[i], vb = sbb[i] - mb[i] * mb[i], cov = sab[i] - ma[i] * mb[i];
                total += ((2 * ma[i] * mb[i] + c1) * (2 * cov + c2)) / ((ma[i] * ma[i] + mb[i] * mb[i] + c1) * (va + vb + c2));
            }
            r.Ssim = total / ma.Length;
            return r;
        }
    }
    // The difference picture (|a - b| per channel, times 4, as grey) saved to pathOut, and the mean
    // difference of each cell of a cols x rows grid, largest first, as "col,row=MAE" (the 0-based cell).
    public static string[] DiffMap(string pathA, string pathB, string pathOut, int cols, int rows)
    {
        using (var A = new Bitmap(pathA))
        using (var B = new Bitmap(pathB)) {
            int w = Math.Min(A.Width, B.Width), h = Math.Min(A.Height, B.Height), sa, sb;
            var a = Pixels(A, out sa);
            var b = Pixels(B, out sb);
            var cell = new double[cols * rows]; var count = new int[cols * rows];
            using (var O = new Bitmap(w, h, PixelFormat.Format32bppArgb)) {
                var d = O.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
                var o = new byte[d.Stride * h];
                for (int y = 0; y < h; y++)
                    for (int x = 0; x < w; x++) {
                        int ia = y * sa + x * 4, ib = y * sb + x * 4, io = y * d.Stride + x * 4;
                        double e = (Math.Abs(a[ia] - b[ib]) + Math.Abs(a[ia + 1] - b[ib + 1]) + Math.Abs(a[ia + 2] - b[ib + 2])) / 3.0;
                        int c = (y * rows / h) * cols + x * cols / w;
                        cell[c] += e; count[c]++;
                        byte v = (byte)Math.Min(255, (int)(e * 4));
                        o[io] = v; o[io + 1] = v; o[io + 2] = v; o[io + 3] = 255;
                    }
                Marshal.Copy(o, 0, d.Scan0, o.Length);
                O.UnlockBits(d);
                O.Save(pathOut, ImageFormat.Png);
            }
            var order = new int[cols * rows];
            for (int i = 0; i < order.Length; i++) { order[i] = i; cell[i] /= Math.Max(1, count[i]); }
            Array.Sort(order, (p, q) => cell[q].CompareTo(cell[p]));
            var res = new string[order.Length];
            for (int i = 0; i < order.Length; i++) res[i] = String.Format("{0},{1}={2:0.0}", order[i] % cols, order[i] / cols, cell[order[i]]);
            return res;
        }
    }
}
