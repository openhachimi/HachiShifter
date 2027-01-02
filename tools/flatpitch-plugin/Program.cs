using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Windows.Forms;

namespace FlatPitch.Hachi
{
    internal static class Program
    {
        internal const string DisplayName = "借刀杀人";

        [STAThread]
        static int Main(string[] args)
        {
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            string root=AppDomain.CurrentDomain.BaseDirectory;
            try
            {
                uint pid;
                if(args.Length!=4 || args[0]!="--hachi-pipe" || args[2]!="--editor-pid" ||
                   !UInt32.TryParse(args[3],out pid) || pid==0)
                {
                    MessageBox.Show("请在 HachiShifter 的「素材管理器」中打开「素材文件夹 ▾」，选择「" + DisplayName + "」。",
                        DisplayName,MessageBoxButtons.OK,MessageBoxIcon.Information);
                    return 0;
                }
                using(var window=new PitchWindow(root,Manifest.Load(root)))
                using(var link=new Link(args[1],pid,window.Receive,window.Disconnected))
                {
                    window.Send=link.Send;
                    window.Shown+=(sender,e)=>{link.Start();window.Read("auto");};
                    Application.Run(window);
                }
                return 0;
            }
            catch(Exception ex)
            {
                MessageBox.Show(ex.Message,DisplayName,MessageBoxButtons.OK,MessageBoxIcon.Warning);
                return 1;
            }
        }
    }
}
