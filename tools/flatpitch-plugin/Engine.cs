// FlatPitch Hachi plug-in. Windows x64. Native model objects belong to the worker.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Web.Script.Serialization;

namespace FlatPitch.Hachi
{
    public class VoiceInfo
    {
        public string code {get;set;}
        public string name {get;set;}
        public string language {get;set;}
        public string sha256 {get;set;}
    }
    public class Manifest
    {
        public int schema {get;set;}
        public string protocol {get;set;}
        public string executable {get;set;}
        public VoiceInfo[] voices {get;set;}
        public static Manifest Load(string directory)
        {
            var path=Path.Combine(directory,"flatpitch.json");
            if (!File.Exists(path) || new FileInfo(path).Length>65536) throw new InvalidDataException("缺少插件清单 flatpitch.json");
            var data=new JavaScriptSerializer().Deserialize<Manifest>(File.ReadAllText(path,Encoding.UTF8));
            if(data==null || data.schema!=1 || data.protocol!="hachi-flatpitch-v1" || data.executable!="FlatPitch.Hachi.exe" ||
               data.voices==null || data.voices.Length<1 || data.voices.Length>10 ||
               data.voices.Any(x=>x==null || !System.Text.RegularExpressions.Regex.IsMatch(x.code??"", @"\AF(?:0[1-9]|10)\z") ||
                 String.IsNullOrEmpty(x.name) || (x.sha256??"").Length!=64) ||
               data.voices.Select(x=>x.code).Distinct().Count()!=data.voices.Length)
                throw new InvalidDataException("插件清单版本或模型编号不正确。");
            return data;
        }
    }
    public class Note
    {
        public double start {get;set;}
        public double duration {get;set;}
        public double midi {get;set;}
        public string label {get;set;}
        public bool target {get;set;}
        public int variationKey {get;set;}
        public int count {get;set;}
        public double End {get{return start+duration;}}
        public bool Touches(Note next){return Math.Abs(next.start-End)<=1e-7;}
        public bool Tie {get{return label=="+" || label=="_" || label=="ー";}}
    }
    public class Response
    {
        public string kind {get;set;}
        public string error {get;set;}
        public string ticket {get;set;}
        public bool focus {get;set;}
        public string track {get;set;}
        public string mode {get;set;}
        public string scope {get;set;}
        public int selected {get;set;}
        public int skipped {get;set;}
        public int targets {get;set;}
        public int points {get;set;}
        public Note[] notes {get;set;}
    }
    public sealed class Settings
    {
        public VoiceInfo Voice;
        public string Language;
        public uint Seed;
        public float Vibrato=1f,Expression=0f;
        public Settings Copy(){return (Settings)MemberwiseClone();}
    }
    public sealed class Curve
    {
        public Response Score;
        public Settings Config;
        public float[][] Raw;
        public float[][] Midi;
        public float Amount;
        // Share the score baseline at touching edges. The two halves of
        // the smoothstep never overlap within a short note.
        static double EdgeWeight(double distance,double span)
        {
            double x=distance/span;
            return .5*(1-x)*(1-x)*(1+.5*x);
        }
        static double Span(Note a,Note b)
        {
            return a.Touches(b)?Math.Min(.030,.5*Math.Min(a.duration,b.duration)):0;
        }
        public Curve Mix(float strength)
        {
            if(strength<0 || strength>1.5f)throw new ArgumentOutOfRangeException("strength");
            var result=new Curve{Score=Score,Config=Config,Raw=Raw,Midi=new float[Raw.Length][],Amount=strength};
            for(int i=0;i<Raw.Length;i++)
            {
                if(Raw[i]==null)continue;
                var notes=Score.notes;
                var n=notes[i];
                double left=i>0 && Raw[i-1]!=null?Span(notes[i-1],n):0;
                double right=i+1<Raw.Length && Raw[i+1]!=null?Span(n,notes[i+1]):0;
                var line=result.Midi[i]=new float[Raw[i].Length];
                for(int j=0;j<line.Length;j++)
                {
                    double basis=n.midi;
                    if(strength!=0 && strength!=1)
                    {
                        double t=Local(n,j);
                        if(t<left)basis+=(notes[i-1].midi-n.midi)*EdgeWeight(t,left);
                        else if(n.duration-t<right)basis+=(notes[i+1].midi-n.midi)*EdgeWeight(n.duration-t,right);
                    }
                    double pitch=strength==1?Raw[i][j]:basis+(Raw[i][j]-basis)*strength;
                    line[j]=(float)Math.Max(0,Math.Min(127,pitch));
                }
            }
            return result;
        }
        public string Packed()
        {
            var data=new byte[Score.points*4];int offset=0;
            for(int i=0;i<Midi.Length;i++)
            {
                if(!Score.notes[i].target)continue;
                var v=Midi[i];
                if(v==null || v.Length!=Score.notes[i].count || v.Any(y=>!(y>=0 && y<=127)))
                    throw new InvalidDataException("音高数据不完整，请重新预测。");
                Buffer.BlockCopy(v,0,data,offset,v.Length*4);
                offset+=v.Length*4;
            }
            if(offset!=data.Length)throw new InvalidDataException("音高帧数与编辑器不一致。");
            return Convert.ToBase64String(data);
        }
        public static double Local(Note n,int k){return k==n.count-1?n.duration:k*.005;}
        public static float Value(Note n,float[] line,double t)
        {
            var a=Math.Min(line.Length-2,Math.Max(0,(int)Math.Floor(t*200.0)));
            double from=Local(n,a),to=Local(n,a+1);
            return (float)(line[a]+(line[a+1]-line[a])*Math.Max(0,Math.Min(1,(t-from)/(to-from))));
        }
    }
    [StructLayout(LayoutKind.Sequential)]
    internal struct FpEvent
    {
        public double start,duration;
        public float midi;
        public uint seed;
        public float vibrato,expression,enhancement;
        public uint slur;
    }

    internal sealed class Model : IDisposable
    {
        [DllImport("kernel32",CharSet=CharSet.Unicode,SetLastError=true)]
        static extern IntPtr LoadLibraryEx(string file,IntPtr reserved,uint flags);
        [DllImport("kernel32",CharSet=CharSet.Ansi,ExactSpelling=true,SetLastError=true)]
        static extern IntPtr GetProcAddress(IntPtr module,string symbol);
        [DllImport("kernel32")] static extern bool FreeLibrary(IntPtr module);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate uint Abi();
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate IntPtr Create([Out]byte[] err,UIntPtr bytes);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate void Close(IntPtr handle);
        [UnmanagedFunctionPointer(CallingConvention.Cdecl,CharSet=CharSet.Ansi)]
        delegate int Melody(IntPtr handle,[In]FpEvent[] notes,UIntPtr count,[MarshalAs(UnmanagedType.LPStr)]string lang,
                            uint improvise,IntPtr hz,IntPtr midi,UIntPtr capacity,[Out]byte[] error,UIntPtr bytes);
        IntPtr library,handle;
        Melody predict;
        Close close;
        readonly byte[] errors=new byte[4096];
        static UIntPtr N(int n){return new UIntPtr(checked((uint)n));}
        T Bind<T>(string name) where T:class
        {
            var p=GetProcAddress(library,name);
            if(p==IntPtr.Zero)throw new InvalidDataException("模型接口不完整 · "+name);
            return (T)(object)Marshal.GetDelegateForFunctionPointer(p,typeof(T));
        }
        Exception Failed()
        {
            return new InvalidDataException(Encoding.UTF8.GetString(errors).Split('\0')[0]);
        }
        public Model(string folder,VoiceInfo voice)
        {
            if(IntPtr.Size!=8 || Marshal.SizeOf(typeof(FpEvent))!=40)throw new PlatformNotSupportedException("需要 64 位 Windows。");
            string path=Path.GetFullPath(Path.Combine(folder,"models","FlatPitch_"+voice.code+".dll"));
            if(!File.Exists(path))throw new FileNotFoundException("未安装这个预测器 · "+voice.code);
            using(var input=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.Read))
            using(var sha=SHA256.Create())
            {
                string hash=BitConverter.ToString(sha.ComputeHash(input)).Replace("-","").ToLowerInvariant();
                if(hash!=voice.sha256)throw new InvalidDataException("模型校验失败 · "+voice.code);
                library=LoadLibraryEx(path,IntPtr.Zero,0x00000800|0x00000100);
            }
            if(library==IntPtr.Zero)throw new InvalidOperationException("无法加载本地模型 · "+voice.code);
            try
            {
                if(Bind<Abi>("fp_abi")()!=1)throw new InvalidDataException("模型接口版本不匹配。");
                close=Bind<Close>("fp_close");predict=Bind<Melody>("fp_melody");
                handle=Bind<Create>("fp_create")(errors,N(errors.Length));
                if(handle==IntPtr.Zero)throw Failed();
            }
            catch{Dispose();throw;}
        }
        public void Dispose()
        {
            if(handle!=IntPtr.Zero){close(handle);handle=IntPtr.Zero;}
            if(library!=IntPtr.Zero){FreeLibrary(library);library=IntPtr.Zero;}
        }
        public float[] Run(FpEvent[] events,string language)
        {
            if(handle==IntPtr.Zero)throw new ObjectDisposedException("model");
            int n=predict(handle,events,N(events.Length),language,1,IntPtr.Zero,IntPtr.Zero,N(0),errors,N(errors.Length));
            if(n<=0 || n>720000)throw Failed();
            var result=new float[n];
            var pin=GCHandle.Alloc(result,GCHandleType.Pinned);
            try{
                int written=predict(handle,events,N(events.Length),language,1,IntPtr.Zero,pin.AddrOfPinnedObject(),N(n),errors,N(errors.Length));
                if(written!=n)throw Failed();
                return result;
            }finally{pin.Free();}
        }
    }
}
