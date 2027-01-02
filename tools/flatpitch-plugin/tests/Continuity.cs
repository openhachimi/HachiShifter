using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading;
using System.Web.Script.Serialization;
using System.Collections.Generic;
class Check
{
 static Type T(string name){return plugin.GetType("FlatPitch.Hachi."+name,true);}
 static Assembly plugin; static string dir; static object voice;
 static bool legacy;
 static void Require(bool ok,string what){if(!ok)throw new Exception(what);}
 static object N(double start,double duration,double midi,bool target) {
  return new {start=start,duration=duration,midi=midi,target=target,count=1+(int)Math.Ceiling(duration*200-1e-7),label="a",variationKey=legacy?0:(int)Math.Round(start*123456)-273800};
 }
 static object Run(double start,double d,double d2,bool firstTarget,int seed,bool lead,double gap=0){
  var items=new List<object>();
  if(lead)items.Add(N(.02,.35,60,false));
  items.Add(N(start,d,60,firstTarget));items.Add(N(start+d+gap,d2,64,true));
  var s=new JavaScriptSerializer();
  int first=1+(int)Math.Ceiling(d*200-1e-7),second=1+(int)Math.Ceiling(d2*200-1e-7);
  var input=s.Deserialize(s.Serialize(new {notes=items,targets=(firstTarget?2:1),points=second+(firstTarget?first:0)}),T("Response"));
  var cfg=Activator.CreateInstance(T("Settings"));T("Settings").GetField("Voice").SetValue(cfg,voice);
  T("Settings").GetField("Seed").SetValue(cfg,(uint)seed);
  return T("Pitch").GetMethod("Generate").Invoke(null,new[]{dir,input,cfg,CancellationToken.None});
 }
 static float[] Samples(object curve,float amount){
  object mixed=T("Curve").GetMethod("Mix").Invoke(curve,new object[]{amount});
  var bytes=Convert.FromBase64String((string)T("Curve").GetMethod("Packed").Invoke(mixed,null));
  var result=new float[bytes.Length/4];Buffer.BlockCopy(bytes,0,result,0,bytes.Length);
  if(!result.All(v=>v>0 && v<127))throw new Exception("invalid points");
  return result;
 }
 static void Main(string[] args) {
  dir=args[0];plugin=Assembly.LoadFrom(Path.Combine(dir,"FlatPitch.Hachi.exe"));
  var manifest=T("Manifest").GetMethod("Load").Invoke(null,new object[]{dir});
  var voices=(Array)T("Manifest").GetProperty("voices").GetValue(manifest,null);
  Console.WriteLine("id repeat selectOnly pts jump100c jump80c jump60c jump150c frac100c frac80c");
  foreach(var v in voices){
   voice=v;var id=T("VoiceInfo").GetProperty("code").GetValue(v,null);
   var x=Run(2.0,.4,.45,true,0,false);
   var y=Samples(x,1f);
   bool repeat=y.SequenceEqual(Samples(Run(2.0,.4,.45,true,0,false),1f));
   bool select=Samples(Run(2.0,.4,.45,false,0,false),1f).SequenceEqual(y.Skip(81));
   Require(repeat && select && y.Length==172,"repeat/selection");
   var flat=Samples(x,0);
   Require(flat.Take(81).All(z=>z==60) && flat.Skip(81).All(z=>z==64),"zero");
   var gap=Run(2,.4,.45,true,0,false,.055);
   var gapMix=Samples(gap,.5f);var gapRaw=Samples(gap,1);
   Require(Math.Abs(gapMix[80]-(gapRaw[80]+60)*.5)<.00001 && Math.Abs(gapMix[81]-(gapRaw[81]+64)*.5)<.00001,"gap");
   var tiny=Samples(Run(2,.005,.2,true,0,false),.6f);
   Require(tiny[1]==tiny[2],"short");
   Console.Write("{0} {1} {2} {3}",id,repeat,select,y.Length);
   foreach(float a in new[]{1f,.8f,.6f,1.5f}){
    var b=Samples(x,a);Require(b[81]==b[80],"seam");Console.Write(" {0:0.0000}",(b[81]-b[80])*100);
   }
   var x2=Run(2.0007,.4005,.4512,true,0,false);
   foreach(float a in new[]{1f,.8f}){
    var b=Samples(x2,a);Require(b[82]==b[81],"off-grid");Console.Write(" {0:0.0000}",(b[82]-b[81])*100);
   }
   Console.WriteLine();
   foreach(bool old in new[]{false,true}){
    legacy=old;
    foreach(int seed in new[]{0,1,2}){
     var a=Samples(Run(2.0,.4,.45,true,seed,false),1f);
     var b=Samples(Run(2.0,.4,.45,true,seed,true),1f);
     Require(a.SequenceEqual(b),"seed");
     if(seed==1 && !old)Require(!a.SequenceEqual(y),"changed version");
     Console.WriteLine("Unrelated early note legacy={0} seed={1} unchanged={2}",old,seed,a.Length);
    }
   }
   legacy=false;
  }
 }
}
