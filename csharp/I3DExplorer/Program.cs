// I3DExplorer -- explorador de .i3d y .mi3d (inspirado en el DICOM explorer de explorer4dicoms)
//
//   I3DExplorer.exe                       vacio: File > Open, o arrastrar un fichero o carpeta
//   I3DExplorer.exe estudio.mi3d          un fichero
//   I3DExplorer.exe D:\carpeta            todos los .i3d / .mi3d de la carpeta y subcarpetas
namespace I3DExplorer;

static class Program
{
    [STAThread]
    static void Main(string[] args)
    {
        ApplicationConfiguration.Initialize();
        Application.Run(new MainForm(args));
    }
}
