// Document.cs -- el .mi3d que se edita: una COPIA DE TRABAJO en %TEMP%\MI3DEditor, sobre la
// que se hace cada operacion (por la DLL: todo o nada, comprobada); el original solo
// cambia al guardar. Las paginas son los miembros presentes, en orden.
using I3D;
using I3DExplorer;

namespace MI3DEditor;

public sealed class Page
{
    public int N;                    // su numero en la copia de trabajo
    public string Tag = "", Note = "";
    public Stack Stack = null!;
}

public sealed class Document : IDisposable
{
    public string? SavePath;         // donde escribe Guardar; null: nuevo, Guardar pregunta
    public readonly string Work;     // la copia de trabajo
    public bool Dirty;
    // como estaba SavePath al abrirlo o guardarlo (tamano y fecha): Guardar no sustituye lo que otro
    // haya escrito desde entonces (2026-12-28, ZD114: un append de i3dtool se perdia sin aviso)
    (long Length, DateTime Time)? saved;
    static (long, DateTime)? Stamp(string f) { var i = new FileInfo(f); return i.Exists ? (i.Length, i.LastWriteTimeUtc) : null; }
    public List<Page> Pages = [];
    public List<I3DEntry> Common = [];   // el resumen del contenedor: lo comun a todas las paginas

    static string TempDir
    {
        get { var d = Path.Combine(Path.GetTempPath(), "MI3DEditor"); Directory.CreateDirectory(d); return d; }
    }
    Document() { Work = Path.Combine(TempDir, $"work_{Environment.ProcessId}_{Guid.NewGuid():N}.mi3d"); }

    public string Title => (SavePath != null ? Path.GetFileName(SavePath) : "untitled.mi3d") + (Dirty ? " *" : "");

    /// <summary>Un .mi3d (se copia a la de trabajo), o uno o mas .i3d como documento nuevo.</summary>
    public static Document Open(string[] files)
    {
        var d = new Document();
        try
        {
            if (files.Length == 1 && files[0].EndsWith(".mi3d", StringComparison.OrdinalIgnoreCase))
            {
                d.saved = Stamp(files[0]);                 // antes de copiar: si cambia a mitad, se nota
                File.Copy(files[0], d.Work, overwrite: true);
                d.SavePath = Path.GetFullPath(files[0]);
            }
            else
            {
                MI3DEdit.WriteFiles(d.Work, files, files.Select(f => Path.GetFileNameWithoutExtension(f)).ToArray());
                d.Dirty = true;
            }
            d.Reload();
            return d;
        }
        catch { d.Dispose(); throw; }
    }

    /// <summary>Vuelve a leer la copia de trabajo: paginas, etiquetas, notas y resumen.</summary>
    public void Reload()
    {
        var list = new List<Page>();
        using (var c = MI3DFile.Open(Work))
        {
            var notes = FileEntry.Notes(c.Header);
            for (int n = 1; n <= c.Count; n++)
            {
                if (!c.Present(n)) continue;
                using var f = c.Member(n)!;
                var p = new Page { N = n, Tag = c.Tag(n), Note = notes.TryGetValue(n, out var t) ? t : "" };
                p.Stack = Stack.FromFile(f, Work, n, p.Tag);
                p.Stack.Note = p.Note;
                list.Add(p);
            }
            Common = c.Entries.Where(e => e.Key.StartsWith("info.")).ToList();
        }
        Pages = list;
    }

    void Changed() { Dirty = true; Reload(); }

    // ---- las operaciones: cada una, UNA llamada a la DLL sobre la copia de trabajo

    /// <summary>Paginas nuevas (de .i3d, o de los miembros de otros .mi3d) delante de la pagina 'at' (0-based; Count: al final).</summary>
    public void Insert(string[] files, int at)
    {
        var i3d = new List<string>(); var tags = new List<string>();
        var tmp = new List<string>();
        try
        {
            foreach (var f in files)
            {
                if (f.EndsWith(".mi3d", StringComparison.OrdinalIgnoreCase))
                {
                    // un PDF dentro de otro: sus paginas, cada una extraida byte a byte
                    using var c = MI3DFile.Open(f);
                    for (int n = 1; n <= c.Count; n++)
                    {
                        if (!c.Present(n)) continue;
                        var x = Path.Combine(TempDir, $"ins_{Guid.NewGuid():N}.i3d");
                        MI3DEdit.Extract(f, n, x);
                        tmp.Add(x); i3d.Add(x); tags.Add(c.Tag(n));
                    }
                }
                else { i3d.Add(f); tags.Add(Path.GetFileNameWithoutExtension(f)); }
            }
            if (i3d.Count == 0) return;
            var before = Pages.Select(p => p.N).ToList();
            int first = MI3DEdit.Append(Work, i3d.ToArray(), tags.ToArray());
            var added = Enumerable.Range(first, i3d.Count).ToList();
            at = Math.Clamp(at, 0, before.Count);
            if (at < before.Count)
            {
                var order = before.Take(at).Concat(added).Concat(before.Skip(at)).ToArray();
                MI3DEdit.Reorder(Work, Work, order);
            }
        }
        finally { foreach (var x in tmp) try { File.Delete(x); } catch { } }
        Changed();
    }

    /// <summary>Quitar paginas (y cerrar los huecos: las demas se renumeran, como en un PDF).</summary>
    public void Delete(IEnumerable<Page> pages)
    {
        var gone = pages.Select(p => p.N).ToHashSet();
        if (gone.Count == 0) return;
        if (gone.Count == Pages.Count) throw new I3DException("badInput", "a document keeps at least one page");
        MI3DEdit.Remove(Work, gone.ToArray());
        MI3DEdit.Reorder(Work, Work, Pages.Select(p => p.N).Where(n => !gone.Contains(n)).ToArray());
        Changed();
    }

    /// <summary>Las paginas en este orden (todas, cada una una vez).</summary>
    public void Reorder(IList<Page> order)
    {
        MI3DEdit.Reorder(Work, Work, order.Select(p => p.N).ToArray());
        Changed();
    }

    public void Extract(Page p, string dst) => MI3DEdit.Extract(Work, p.N, dst);

    public void Relabel(Page p, string tag, string note) { MI3DEdit.Relabel(Work, p.N, tag, note); Changed(); }

    /// <summary>Los atributos de una pagina, con un guion (set / visible / hidden / remove).</summary>
    public I3DEditChange[] Edit(Page p, string script)
    {
        var ch = MI3DEdit.EditMember(Work, Work, p.N, script);
        Changed();
        return ch;
    }

    public string Anonymize(string profileText)
    {
        var r = MI3DEdit.Anonymize(Work, Work, profileText);
        Changed();
        return r;
    }

    /// <summary>dst es el fichero que se abrio (o se guardo) y ya no esta como entonces.</summary>
    public bool ChangedOnDisk(string dst) =>
        SavePath != null && string.Equals(Path.GetFullPath(dst), SavePath, StringComparison.OrdinalIgnoreCase)
        && Stamp(dst) is { } now && now != saved;

    /// <summary>Guardar: la copia de trabajo, compactada (sin huecos ni bytes sin referencia), a dst.
    /// Si otro programa cambio dst desde que se abrio, un error (ZD114).</summary>
    public void Save(string dst) => Save(dst, force: false);

    /// <summary>Guardar; force: aunque dst haya cambiado desde que se abrio (se pregunto antes).</summary>
    public void Save(string dst, bool force)
    {
        void Check() { if (!force && ChangedOnDisk(dst)) throw new I3DException("changed", $"'{dst}' was changed by another program after it was opened here: nothing saved"); }
        Check();
        MI3DEdit.Compact(Work, renumber: true);
        string tmp = dst + ".saving";
        try
        {
            File.Copy(Work, tmp, overwrite: true);
            Check();                                       // y otra vez, justo antes de sustituirlo
            File.Move(tmp, dst, overwrite: true);
        }
        catch { try { File.Delete(tmp); } catch { } throw; }
        saved = Stamp(dst);
        using (MI3DFile.Open(dst)) { }                     // que se lee
        SavePath = Path.GetFullPath(dst);
        Dirty = false;
        Reload();
    }

    public void Dispose()
    {
        try { if (File.Exists(Work)) File.Delete(Work); } catch { }
    }
}
