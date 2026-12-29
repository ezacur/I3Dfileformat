// Planes.cs -- el nombre del plano de un stack, como slicePlaneName de DICOMstack.m: AX / COR / SAG
// si su normal esta a menos de 0,02 rad (1,15 grados) de un eje del paciente, el umbral de
// DICOMstack (2026-12-28, ZE102; era 1e-3: a 0,1 y 1 grado salia sa / lvot), y si no la vista cardiaca mas
// cercana (hla, vla, lvot, sa; PlaneClouds.cs). Y el color de cada nombre (arbol, navegador, leyenda).
namespace I3DExplorer;

static class Planes
{
    public static readonly string[] Order = ["AX", "COR", "SAG", "sa", "hla", "vla", "lvot", "unk"];

    static readonly Dictionary<string, Color> colors = new(StringComparer.OrdinalIgnoreCase)
    {
        ["AX"] = Color.FromArgb(31, 119, 180),     // azul
        ["COR"] = Color.FromArgb(44, 160, 44),     // verde
        ["SAG"] = Color.FromArgb(240, 120, 0),     // naranja
        ["sa"] = Color.FromArgb(148, 80, 200),     // morado
        ["hla"] = Color.FromArgb(0, 160, 170),     // turquesa
        ["vla"] = Color.FromArgb(215, 70, 160),    // rosa
        ["lvot"] = Color.FromArgb(150, 110, 40),   // ocre
        ["unk"] = Color.FromArgb(128, 128, 128),   // gris
    };

    public static Color ColorOf(string name) => colors.TryGetValue(name, out var c) ? c : colors["unk"];

    /// <summary>Lo que significa cada nombre (la leyenda).</summary>
    public static string Meaning(string name) => name switch
    {
        "AX" => "axial", "COR" => "coronal", "SAG" => "sagittal",
        "sa" => "short axis", "hla" => "4-chamber (hla)", "vla" => "2-chamber (vla)", "lvot" => "LVOT",
        _ => "unknown",
    };

    const double ANG = 0.02;                       // rad; el mismo en preview/I3DShell.cpp

    /// <summary>El nombre del plano de normal n (LPS), como slicePlaneName.</summary>
    public static string Name(V3 n)
    {
        if (!(n.Norm > 0) || double.IsNaN(n.Norm)) return "unk";
        n = n.Unit;
        if (D(n, new V3(0, 0, 1)) < ANG) return "AX";
        if (D(n, new V3(0, 1, 0)) < ANG) return "COR";
        if (D(n, new V3(1, 0, 0)) < ANG) return "SAG";
        (string name, double[][] cloud)[] views = [("hla", PlaneClouds.CloudHLA), ("vla", PlaneClouds.CloudVLA), ("lvot", PlaneClouds.CloudLVOT), ("sa", PlaneClouds.CloudSA)];
        string best = "unk"; double bd = double.MaxValue;
        foreach (var (name, cloud) in views)
            foreach (var ea in cloud)
            {
                double e = ea[0], a = ea[1];
                double d = D(n, new V3(Math.Cos(e) * Math.Cos(a), Math.Cos(e) * Math.Sin(a), Math.Sin(e)));
                if (d < bd) { bd = d; best = name; }
            }
        return best;
    }

    // el angulo entre dos normales, sin signo (d2normal de DICOMstack)
    static double D(V3 x, V3 y)
    {
        double d1 = (x - y).Norm, d2 = (x + y).Norm;
        return 2 * Math.Min(Math.Asin(Math.Min(1, d1 / 2)), Math.Asin(Math.Min(1, d2 / 2)));
    }

    /// <summary>Un cuadrado del color de cada nombre, para el arbol (claves: los nombres, y
    /// "file", "mi3d", "folder", "warn").</summary>
    public static ImageList Icons()
    {
        var il = new ImageList { ImageSize = new Size(16, 16), ColorDepth = ColorDepth.Depth32Bit };
        foreach (var n in Order)
        {
            var b = new Bitmap(16, 16);
            using (var g = Graphics.FromImage(b))
            {
                using var br = new SolidBrush(ColorOf(n));
                g.FillRectangle(br, 3, 3, 10, 10);
                g.DrawRectangle(Pens.DimGray, 3, 3, 10, 10);
            }
            il.Images.Add(n, b);
        }
        il.Images.Add("folder", Draw(g => { g.FillRectangle(Brushes.Khaki, 1, 4, 14, 10); g.DrawRectangle(Pens.DarkGoldenrod, 1, 4, 14, 10); g.FillRectangle(Brushes.Khaki, 1, 2, 6, 3); }));
        il.Images.Add("i3d", Draw(g => { g.FillRectangle(Brushes.White, 3, 1, 10, 14); g.DrawRectangle(Pens.SlateGray, 3, 1, 10, 14); g.FillRectangle(Brushes.SteelBlue, 5, 5, 6, 6); }));
        il.Images.Add("mi3d", Draw(g =>
        {
            g.FillRectangle(Brushes.White, 5, 0, 10, 12); g.DrawRectangle(Pens.SlateGray, 5, 0, 10, 12);
            g.FillRectangle(Brushes.White, 1, 3, 10, 12); g.DrawRectangle(Pens.SlateGray, 1, 3, 10, 12);
            g.FillRectangle(Brushes.SteelBlue, 3, 6, 6, 6);
        }));
        il.Images.Add("patient", Draw(g =>
        {
            g.FillEllipse(Brushes.SlateGray, 5, 1, 6, 6);
            g.FillPie(Brushes.SlateGray, 2, 8, 12, 14, 180, 180);
        }));
        il.Images.Add("warn", Draw(g => { g.FillPolygon(Brushes.Orange, new[] { new Point(8, 1), new Point(15, 14), new Point(1, 14) }); g.DrawString("!", SystemFonts.SmallCaptionFont!, Brushes.Black, 5, 2); }));
        return il;

        static Bitmap Draw(Action<Graphics> f) { var b = new Bitmap(16, 16); using (var g = Graphics.FromImage(b)) { g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias; f(g); } return b; }
    }
}
