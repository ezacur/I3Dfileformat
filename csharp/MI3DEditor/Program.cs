// MI3D Editor: un .mi3d como un PDF, cada .i3d una pagina. Anadir, extraer, quitar
// y reordenar paginas, editar sus atributos, su etiqueta y su nota. Todo por la DLL
// (MI3DEdit), sobre una COPIA de trabajo: el original solo cambia al guardar.
//
//   MI3DEditor.exe                     vacio
//   MI3DEditor.exe estudio.mi3d        abrir un .mi3d
//   MI3DEditor.exe a.i3d b.i3d ...     un documento nuevo con esas paginas
//   ... --select N --shot F.png        (pruebas) elegir la pagina N, guardar la ventana en F.png y salir
namespace MI3DEditor;

static class Program
{
    [STAThread]
    static void Main(string[] args)
    {
        ApplicationConfiguration.Initialize();
        Application.Run(new MainForm(args));
    }
}
