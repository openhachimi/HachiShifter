using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
namespace FlatPitch.Hachi
{
    class BuildIcon
    {
        public static void Main(string[] args)
        {
            string root=args[0];
            var sizes=new int[]{16,24,32,48,64,128,256};
            using(var output=new BinaryWriter(File.Create(Path.Combine(root,"flatpitch.ico"))))
            {
                output.Write((ushort)0);output.Write((ushort)1);output.Write((ushort)sizes.Length);
                int pos=6+16*sizes.Length;
                foreach(int px in sizes)
                {
                    using(var memory=new MemoryStream())
                    using(var bmp=new Bitmap(px,px,PixelFormat.Format32bppArgb))
                    {
                        using(var g=Graphics.FromImage(bmp)){Look.Init(g);Look.Logo(g,0,0,px);}
                        bmp.Save(memory,ImageFormat.Png);
                        if(px==48)File.WriteAllBytes(Path.Combine(root,"flatpitch.png"),memory.ToArray());
                        output.Write((byte)(px%256));output.Write((byte)(px%256));output.Write((ushort)0);
                        output.Write((ushort)1);output.Write((ushort)32);output.Write((int)memory.Length);output.Write(pos);
                        var next=output.BaseStream.Position;
                        output.BaseStream.Seek(pos,SeekOrigin.Begin);output.Write(memory.ToArray());
                        pos+=(int)memory.Length;output.BaseStream.Seek(next,SeekOrigin.Begin);
                    }
                }
            }
        }
    }
}
