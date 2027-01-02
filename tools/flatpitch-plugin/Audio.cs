using System;
using System.IO;
using System.Text;
using System.Linq;

namespace FlatPitch.Hachi
{
    // A quiet mono pitch monitor. Only the user's target note intervals sound.
    internal static class Audio
    {
        public static MemoryStream Wave(Curve curve,double begin,double end)
        {
            const int rate=24000;
            int samples=(int)Math.Ceiling((end-begin)*rate);
            if(samples<=0 || samples>90*rate)throw new ArgumentOutOfRangeException("duration");
            var pcm=new short[samples];double phase=0;
            var notes=curve.Score.notes;
            for(int i=0;i<notes.Length;i++)
            {
                var n=notes[i];
                if(!n.target || n.End<=begin || n.start>=end)continue;
                bool prev=i>0 && notes[i-1].target && Math.Abs(notes[i-1].End-n.start)<1e-6;
                bool next=i+1<notes.Length && notes[i+1].target && Math.Abs(notes[i+1].start-n.End)<1e-6;
                int a=Math.Max(0,(int)Math.Ceiling((n.start-begin)*rate)),b=Math.Min(samples,(int)Math.Ceiling((n.End-begin)*rate));
                for(int j=a;j<b;j++)
                {
                    double t=begin+(double)j/rate-n.start;
                    double m=Curve.Value(n,curve.Midi[i],t);
                    double f=Math.Min(rate*.43,440*Math.Pow(2,(m-69)/12.0));
                    phase+=2*Math.PI*f/rate;
                    if(phase>2*Math.PI)phase-=2*Math.PI;
                    double gain=Math.Min(1,Math.Min(j,samples-1-j)/(rate*.006));
                    if(!prev)gain=Math.Min(gain,t/.006);
                    if(!next)gain=Math.Min(gain,(n.duration-t)/.008);
                    pcm[j]=(short)(Math.Sin(phase)*6500*Math.Max(0,gain));
                }
            }
            var stream=new MemoryStream(44+samples*2);
            using(var w=new BinaryWriter(stream,Encoding.ASCII,true))
            {
                w.Write(Encoding.ASCII.GetBytes("RIFF"));w.Write(36+samples*2);
                w.Write(Encoding.ASCII.GetBytes("WAVEfmt "));w.Write(16);w.Write((short)1);w.Write((short)1);
                w.Write(rate);w.Write(rate*2);w.Write((short)2);w.Write((short)16);
                w.Write(Encoding.ASCII.GetBytes("data"));w.Write(samples*2);
                var raw=new byte[samples*2];Buffer.BlockCopy(pcm,0,raw,0,raw.Length);w.Write(raw);
            }
            stream.Position=0;return stream;
        }
    }
}
