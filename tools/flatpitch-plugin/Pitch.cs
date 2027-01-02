using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading;

namespace FlatPitch.Hachi
{
    internal static class Pitch
    {
        static double Gap(Note a,Note b){return b.start-a.End;}
        static uint VariationSeed(uint seed,Note note,int localIndex)
        {
            if(seed==0)return 0;
            // Older hosts omit the stable key. Their fallback is local to this phrase.
            uint key=unchecked((uint)(note.variationKey!=0?note.variationKey:localIndex));
            uint mixed=unchecked(seed+0x9e3779b9u*key);
            return mixed!=0?mixed:seed;
        }
        static bool Valid(Note n){return n.duration>=.004999999 && n.duration<=50 && n.start>=0 && n.midi>=0 && n.midi<=127;}
        static int Grid(double time){return (int)Math.Ceiling(time*200.0-1e-7);}
        static float At(float[] y,double t,int a,int b)
        {
            var p=Math.Max(a,Math.Min(b,t*200.0));
            var j=(int)Math.Floor(p);
            return j>=b?y[b]:(float)(y[j]+(y[j+1]-y[j])*(p-j));
        }

        // Short gaps use the neighbouring score as context. Distant unselected
        // material never invalidates a phrase. Clip time remains project time.
        public static Curve Generate(string dir,Response score,Settings config,CancellationToken cancel)
        {
            var notes=score.notes;
            if(notes==null || notes.Length==0 || notes.Length>16000 || score.points>360000 ||
               notes.Count(n=>n.target)!=score.targets || score.targets<1)throw new InvalidDataException("请重新读取当前音轨。");
            var output=new float[notes.Length][];
            int first=0;
            cancel.ThrowIfCancellationRequested();
            using(var model=new Model(dir,config.Voice))
            {
                while(first<notes.Length)
                {
                    cancel.ThrowIfCancellationRequested();
                    int end=first+1;
                    while(end<notes.Length && Gap(notes[end-1],notes[end])<.5)end++;
                    int lo=first,hi=end-1;
                    while(lo<end && !notes[lo].target)lo++;
                    if(lo>=end){first=end;continue;}
                    while(hi>lo && !notes[hi].target)hi--;
                    // Restrict context on either side of the selected portion if
                    // unrelated overlapping notes or invalid lengths are present.
                    int left=lo,right=hi+1;
                    while(left>first && Valid(notes[left-1]) && Gap(notes[left-1],notes[left])>=-1e-7 &&
                          notes[lo].start-notes[left-1].start<=30.0)left--;
                    while(right<end && Valid(notes[right]) && Gap(notes[right-1],notes[right])>=-1e-7 &&
                          notes[right].End-notes[hi].End<=30.0)right++;
                    double origin=Math.Floor(notes[left].start*200.0)/200.0;
                    var events=new FpEvent[right-left];
                    if(notes[right-1].End-origin>3600.0)throw new ArgumentException("乐句过长，请缩小选区。");
                    for(int i=left;i<right;i++)
                    {
                        Note n=notes[i];
                        if(!Valid(n))throw new ArgumentException("单个音符需在 5 毫秒至 50 秒之间。");
                        if(i>left && Gap(notes[i-1],n)<-1e-7)
                            throw new ArgumentException(String.Format("{0:0.000} 秒处有重叠音符，请选择单声部乐句。",n.start));
                        events[i-left]=new FpEvent{
                            start=n.start-origin,duration=n.duration,midi=(float)n.midi,
                            vibrato=config.Vibrato,expression=config.Expression,enhancement=1f,
                            seed=VariationSeed(config.Seed,n,i-left),
                            slur=i>left && n.Tie && notes[i-1].Touches(n)?1u:0u};
                    }
                    var line=model.Run(events,config.Language);
                    for(int i=left;i<right;i++)
                    {
                        Note n=notes[i];
                        if(!n.target)continue;
                        var count=1+Grid(n.duration);
                        if(count!=n.count)throw new InvalidDataException("输入时间精度不一致，无法写入。");
                        int a=Grid(n.start-origin),b=Grid(n.End-origin)-1;
                        if(i>left && notes[i-1].Touches(n))a=Math.Max(0,a-1);
                        if(i+1<right && n.Touches(notes[i+1]))b=Math.Min(line.Length-1,b+1);
                        if(a<0 || b<a || b>=line.Length)throw new InvalidDataException("音符边界超出预测帧。");
                        var curve=output[i]=new float[count];
                        for(int j=0;j<count;j++)
                        {
                            float y=At(line,n.start-origin+Curve.Local(n,j),a,b);
                            if(Single.IsNaN(y) || Single.IsInfinity(y))throw new InvalidDataException("没有得到有效音高。");
                            curve[j]=y;
                        }
                    }
                    first=end;
                }
            }
            return new Curve{Score=score,Config=config,Raw=output}.Mix(1);
        }
    }
}
