// Model.cs -- lo que el explorador sabe de un .i3d o de un miembro de un .mi3d: su
// geometria (sin leer data), y, al pedirlo, su data como float y su thumbnail.
// Todo por I3DFile / MI3DFile (las DLL); aqui solo se calcula.
using I3D;

namespace I3DExplorer;

/// <summary>Un stack: un .i3d, o el miembro N de un .mi3d.</summary>
public sealed class Stack
{
    public string Path = "";          // el fichero (.i3d o .mi3d)
    public int Member;                // 0: un .i3d; n >= 1: el miembro n del .mi3d
    public string Tag = "";           // la etiqueta del miembro, o el nombre del .i3d
    public string Note = "";          // su nota en el .mi3d (SPEC 14.7)
    public double[] X = [], Y = [], Z = [], T = [];
    public double[,] A = new double[4, 4];       // world = A * [X(i); Y(j); Z(k); 1]
    public long[] Shape = [];
    public string DataType = "";
    public int NI => X.Length;
    public int NJ => Y.Length;
    public int NK => Z.Length;
    public int NT => T.Length;
    public int NC => Shape.Length > 4 ? (int)Shape.Skip(4).Aggregate(1L, (a, b) => a * b) : 1;

    // ---- leer
    /// <summary>El .i3d, o el miembro leido en su sitio dentro del .mi3d (i3d_open_window).</summary>
    public I3DFile Open()
    {
        if (Member == 0) return I3DFile.Open(Path);
        using var c = MI3DFile.Open(Path);
        return c.Member(Member) ?? throw new I3DException("missingMember", $"member {Member} is a hole");
    }

    public static Stack FromFile(I3DFile f, string path, int member, string tag)
    {
        var s = new Stack { Path = path, Member = member, Tag = tag };
        s.X = f.X; s.Y = f.Y; s.Z = f.Z; s.T = f.T;
        var m = f.Transform;
        for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) s.A[r, c] = m[r, c];
        s.Shape = f.Shape;
        s.DataType = f.DataType;
        return s;
    }

    // ---- la data, como float, entera (o solo el primer instante si es muy grande)
    public float[]? Data;
    public bool FirstFrameOnly;
    public (float lo, float hi) Window;           // 2.o y 98.o percentil

    public void LoadData(long maxBytes = 1L << 30)
    {
        if (Data != null) return;
        using var f = Open();
        FirstFrameOnly = f.DataBytes > maxBytes;
        var (a, _) = FirstFrameOnly ? f.ReadFirstFrame() : f.ReadData();
        Data = ToFloat(a);
        Window = Percentiles(Data, 0.02, 0.98);
    }

    static float[] ToFloat(Array a)
    {
        var o = new float[a.Length];
        switch (a)
        {
            case byte[] v: for (int i = 0; i < v.Length; i++) o[i] = v[i]; break;
            case sbyte[] v: for (int i = 0; i < v.Length; i++) o[i] = v[i]; break;
            case short[] v: for (int i = 0; i < v.Length; i++) o[i] = v[i]; break;
            case ushort[] v: for (int i = 0; i < v.Length; i++) o[i] = v[i]; break;
            case int[] v: for (int i = 0; i < v.Length; i++) o[i] = v[i]; break;
            case uint[] v: for (int i = 0; i < v.Length; i++) o[i] = v[i]; break;
            case long[] v: for (int i = 0; i < v.Length; i++) o[i] = v[i]; break;
            case ulong[] v: for (int i = 0; i < v.Length; i++) o[i] = v[i]; break;
            case float[] v: Array.Copy(v, o, v.Length); break;
            case double[] v: for (int i = 0; i < v.Length; i++) o[i] = (float)v[i]; break;
        }
        return o;
    }

    // percentiles sobre una muestra (rapido; basta para la ventana)
    public static (float, float) Percentiles(float[] d, double plo, double phi)
    {
        int n = d.Length;
        if (n == 0) return (0, 1);
        int step = Math.Max(1, n / 200000);
        var s = new List<float>(n / step + 1);
        for (int i = 0; i < n; i += step) if (!float.IsNaN(d[i])) s.Add(d[i]);
        if (s.Count == 0) return (0, 1);
        s.Sort();
        float lo = s[(int)(plo * (s.Count - 1))], hi = s[(int)(phi * (s.Count - 1))];
        if (hi <= lo) { lo = s[0]; hi = s[^1]; }
        if (hi <= lo) hi = lo + 1;
        return (lo, hi);
    }

    /// <summary>El valor del voxel (i,j,k,t), componente c (orden columna: i el mas rapido).</summary>
    public float Value(int i, int j, int k, int t, int c = 0)
    {
        int nt = FirstFrameOnly ? 1 : NT;
        if (FirstFrameOnly) t = 0;
        long idx = i + (long)NI * (j + (long)NJ * (k + (long)NK * (t + (long)nt * c)));
        return Data![idx];
    }

    // ---- el thumbnail (uint8 {r c 1|3 f}, orden columna), al pedirlo
    public (byte[] data, long[] shape)? Thumbnail;
    bool thumbTried;
    public (byte[] data, long[] shape)? GetThumbnail()
    {
        if (thumbTried) return Thumbnail;
        thumbTried = true;
        try { using var f = Open(); Thumbnail = f.ReadThumbnail(); } catch { Thumbnail = null; }
        return Thumbnail;
    }

    // ---- info.*: todas (las de la vista y las de la parte oculta), y cuales estan a la vista: las
    // que aparecen en el texto de la cabecera tal cual se escribio (i3d_header: la parte <hidden>
    // sigue oculta en el, SPEC 1.2)
    public IReadOnlyDictionary<string, object>? Info;
    public HashSet<string> VisibleKeys = [];
    public bool HasHiddenPart, IsI3Db;
    public IReadOnlyDictionary<string, object> GetInfo()
    {
        lock (this) return GetInfo_();
    }
    IReadOnlyDictionary<string, object> GetInfo_()
    {
        if (Info != null) return Info;
        try
        {
            using var f = Open();
            Info = f.Info;
            string h = f.Header;
            IsI3Db = f.IsHidden;
            HasHiddenPart = System.Text.RegularExpressions.Regex.IsMatch(h, @"^header\s*=\s*<(hidden|folded)",System.Text.RegularExpressions.RegexOptions.Multiline);
            foreach (System.Text.RegularExpressions.Match m in System.Text.RegularExpressions.Regex.Matches(h, @"^info\.([^\s(=]+)", System.Text.RegularExpressions.RegexOptions.Multiline))
                VisibleKeys.Add(m.Groups[1].Value);
        }
        catch { Info = new Dictionary<string, object>(); }
        return Info;
    }

    /// <summary>Un info.* como un texto (el primero de una lista), o "".</summary>
    public static string Text(IReadOnlyDictionary<string, object> info, string key) => info.TryGetValue(key, out var v) ? v switch
    {
        string s => s,
        string[] t when t.Length > 0 => t[0],
        double[] d when d.Length > 0 => d[0].ToString("G10", System.Globalization.CultureInfo.InvariantCulture),
        _ => "",
    } : "";

    // ---- el plano (como slicePlaneName de DICOMstack), de su geometria
    string? plane;
    public string Plane => plane ??= Planes.Name(new V3(A[0, 0], A[1, 0], A[2, 0]).Cross(new V3(A[0, 1], A[1, 1], A[2, 1])));

    /// <summary>En el arbol de "unused" (no se dibuja en el navegador). No se guarda.</summary>
    public bool Unused;

    /// <summary>Cuantas imagenes 2-D: cortes por instantes.</summary>
    public long Frames => (long)NK * Math.Max(1, NT);

    // ---- geometria
    /// <summary>El indice continuo de un valor en una rejilla (interpolado; fuera, extrapolado
    /// con el primer o el ultimo paso). Vale para rejillas no uniformes.</summary>
    public static double GridIndex(double[] g, double v)
    {
        int n = g.Length;
        if (n == 1) return v - g[0];
        if (v <= g[0]) return (v - g[0]) / (g[1] - g[0]);
        if (v >= g[n - 1]) return n - 1 + (v - g[n - 1]) / (g[n - 1] - g[n - 2]);
        int lo = 0, hi = n - 1;
        while (hi - lo > 1) { int m = (lo + hi) / 2; if (g[m] <= v) lo = m; else hi = m; }
        return lo + (v - g[lo]) / (g[hi] - g[lo]);
    }

    /// <summary>El valor de una rejilla en un indice continuo (inverso de GridIndex).</summary>
    public static double GridValue(double[] g, double idx)
    {
        int n = g.Length;
        if (n == 1) return g[0] + idx;
        if (idx <= 0) return g[0] + idx * (g[1] - g[0]);
        if (idx >= n - 1) return g[n - 1] + (idx - (n - 1)) * (g[n - 1] - g[n - 2]);
        int lo = (int)Math.Floor(idx);
        return g[lo] + (idx - lo) * (g[lo + 1] - g[lo]);
    }

    /// <summary>El punto del paciente del indice continuo (i,j,k) (0-based).</summary>
    public V3 World(double i, double j, double k)
    {
        double x = GridValue(X, i), y = GridValue(Y, j), z = GridValue(Z, k);
        return new V3(A[0, 0] * x + A[0, 1] * y + A[0, 2] * z + A[0, 3],
                      A[1, 0] * x + A[1, 1] * y + A[1, 2] * z + A[1, 3],
                      A[2, 0] * x + A[2, 1] * y + A[2, 2] * z + A[2, 3]);
    }

    /// <summary>El indice continuo (i,j,k) de un punto del paciente.</summary>
    public (double i, double j, double k) Index(V3 p)
    {
        var q = Inverse3(A);
        double dx = p.X - A[0, 3], dy = p.Y - A[1, 3], dz = p.Z - A[2, 3];
        double x = q[0, 0] * dx + q[0, 1] * dy + q[0, 2] * dz;
        double y = q[1, 0] * dx + q[1, 1] * dy + q[1, 2] * dz;
        double z = q[2, 0] * dx + q[2, 1] * dy + q[2, 2] * dz;
        return (GridIndex(X, x), GridIndex(Y, y), GridIndex(Z, z));
    }

    double[,]? inv;
    double[,] Inverse3(double[,] a)
    {
        if (inv != null) return inv;
        double a00 = a[0, 0], a01 = a[0, 1], a02 = a[0, 2], a10 = a[1, 0], a11 = a[1, 1], a12 = a[1, 2], a20 = a[2, 0], a21 = a[2, 1], a22 = a[2, 2];
        double det = a00 * (a11 * a22 - a12 * a21) - a01 * (a10 * a22 - a12 * a20) + a02 * (a10 * a21 - a11 * a20);
        if (Math.Abs(det) < 1e-300) det = 1e-300;
        inv = new double[3, 3]
        {
            { (a11 * a22 - a12 * a21) / det, (a02 * a21 - a01 * a22) / det, (a01 * a12 - a02 * a11) / det },
            { (a12 * a20 - a10 * a22) / det, (a00 * a22 - a02 * a20) / det, (a02 * a10 - a00 * a12) / det },
            { (a10 * a21 - a11 * a20) / det, (a01 * a20 - a00 * a21) / det, (a00 * a11 - a01 * a10) / det },
        };
        return inv;
    }

    /// <summary>Las 4 esquinas del plano k (los bordes de los pixeles: -0.5 .. n-0.5), en orden
    /// (0,0) (ni,0) (ni,nj) (0,nj).</summary>
    public V3[] PlaneCorners(double k)
    {
        double i0 = -0.5, i1 = NI - 0.5, j0 = -0.5, j1 = NJ - 0.5;
        return [World(i0, j0, k), World(i1, j0, k), World(i1, j1, k), World(i0, j1, k)];
    }

    /// <summary>Las 8 esquinas de la caja del volumen (sus pixeles y sus cortes enteros; un
    /// stack de un corte, su plano).</summary>
    public V3[] BoxCorners()
    {
        double k0 = NK > 1 ? -0.5 : 0, k1 = NK > 1 ? NK - 0.5 : 0;
        var a = PlaneCorners(k0); var b = PlaneCorners(k1);
        return [a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3]];
    }

    public V3 Center() => World((NI - 1) / 2.0, (NJ - 1) / 2.0, (NK - 1) / 2.0);

    public string Summary() =>
        $"{string.Join(" x ", Shape)} {DataType}";
}

public readonly record struct V3(double X, double Y, double Z)
{
    public static V3 operator +(V3 a, V3 b) => new(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
    public static V3 operator -(V3 a, V3 b) => new(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
    public static V3 operator *(double s, V3 a) => new(s * a.X, s * a.Y, s * a.Z);
    public double Dot(V3 b) => X * b.X + Y * b.Y + Z * b.Z;
    public V3 Cross(V3 b) => new(Y * b.Z - Z * b.Y, Z * b.X - X * b.Z, X * b.Y - Y * b.X);
    public double Norm => Math.Sqrt(Dot(this));
    public V3 Unit => Norm > 0 ? (1 / Norm) * this : this;
}

/// <summary>Un paciente de la tabla: los ficheros cuyo nombre empieza por su Person.</summary>
public sealed class Patient
{
    public string Person = "";
    public List<FileEntry> Files = [];
}

/// <summary>Un fichero del arbol: un .i3d (un stack) o un .mi3d (sus miembros).</summary>
public sealed class FileEntry
{
    public string Path = "";
    public bool IsContainer;
    public List<Stack>? Stacks;          // al abrirlo
    public string? Error;
    public string Header = "";

    // ---- lo que dice la tabla de estudios (del primer stack: lo comun del estudio)
    public string Person = "", PatientID = "", Sex = "", Age = "", StudyDate = "", StudyDescription = "", Modality = "";
    public long Frames, Bytes;
    public bool Summarized;

    readonly object gate = new();

    /// <summary>Sus stacks (la geometria, sin data). Se puede llamar desde cualquier hilo.</summary>
    public void Load()
    {
        lock (gate)
        {
            if (Stacks != null) return;
            var list = new List<Stack>();
            try
            {
                if (!IsContainer)
                {
                    using var f = I3DFile.Open(Path);
                    list.Add(Stack.FromFile(f, Path, 0, System.IO.Path.GetFileName(Path)));
                }
                else
                {
                    using var c = MI3DFile.Open(Path);
                    Header = c.Header;
                    var notes = Notes(Header);
                    for (int n = 1; n <= c.Count; n++)
                    {
                        if (!c.Present(n)) continue;
                        using var f = c.Member(n)!;
                        var s = Stack.FromFile(f, Path, n, c.Tag(n));
                        if (notes.TryGetValue(n, out var t)) s.Note = t;
                        list.Add(s);
                    }
                }
            }
            catch (Exception e) { Error = e.Message; }
            Stacks = list;
        }
    }

    /// <summary>El paciente, del nombre del fichero: convert_to_MI3D lo nombra <Person>.<Study>.mi3d
    /// (Person, el de DICOMstack). Sin un punto antes de la extension, "".</summary>
    public static string PersonOf(string path)
    {
        string n = System.IO.Path.GetFileNameWithoutExtension(path);
        int d = n.IndexOf('.');
        return d > 0 ? n[..d] : "";
    }

    /// <summary>Load y lo de la tabla: el paciente y el estudio, del info.* del primer stack.</summary>
    public void Summarize()
    {
        Load();
        lock (gate)
        {
            if (Summarized) return;
            try { Bytes = new FileInfo(Path).Length; } catch { }
            Person = PersonOf(Path);
            Frames = Stacks!.Sum(s => s.Frames);
            if (Stacks!.Count > 0)
            {
                var i = Stacks[0].GetInfo();
                PatientID = Stack.Text(i, "PatientID");
                Sex = Stack.Text(i, "PatientSex"); Age = Stack.Text(i, "PatientAge");
                StudyDate = Stack.Text(i, "StudyDate"); StudyDescription = Stack.Text(i, "StudyDescription");
                Modality = Stack.Text(i, "Modality");
                if (StudyDate.Length == 8 && StudyDate.All(char.IsDigit)) StudyDate = $"{StudyDate[..4]}-{StudyDate[4..6]}-{StudyDate[6..]}";
            }
            Summarized = true;
        }
    }

    /// <summary>Las notas de un .mi3d (SPEC 14.7): el bloque "# -- titulo" cuya linea siguiente es
    /// "#  i3d(n)"; el texto, desde la columna tras el i3d(n) mas largo y dos blancos.</summary>
    public static Dictionary<int, string> Notes(string header)
    {
        var o = new Dictionary<int, string>();
        var L = header.Replace("\r", "").Split('\n');
        static int Tok(string l, out int end)
        {
            end = 0;
            if (!l.StartsWith("#  i3d(")) return 0;
            int q = 7; while (q < l.Length && char.IsDigit(l[q])) q++;
            if (q == 7 || q >= l.Length || l[q] != ')') return 0;
            end = q + 1; return int.Parse(l[7..q]);
        }
        for (int i = 0; i + 1 < L.Length; i++)
        {
            if (!L[i].StartsWith("# -- ") || Tok(L[i + 1], out _) == 0) continue;
            int j = i + 1, col = 0;
            for (; j < L.Length && L[j].Length > 0 && L[j][0] == '#'; j++) if (Tok(L[j], out int e) != 0) col = Math.Max(col, e + 2);
            int n = 0;
            for (int k = i + 1; k < j; k++)
            {
                int t = Tok(L[k], out _); if (t != 0) n = t;
                string s = L[k].Length > col ? L[k][col..].TrimEnd() : "";
                if (s.Length > 0 && n > 0) o[n] = o.TryGetValue(n, out var p) ? p + "\n" + s : s;
            }
            break;
        }
        return o;
    }
}
