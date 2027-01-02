using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Media;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
using Timer=System.Windows.Forms.Timer;

namespace FlatPitch.Hachi
{
    internal sealed class PitchWindow : Form
    {
        internal Action<object> Send;
        internal readonly VoiceList bank=new VoiceList();
        internal readonly Piano piano=new Piano();
        internal readonly Dial amount=new Dial("音高变化",0,150,100),vibrato=new Dial("颤音",0,200,100),expression=new Dial("表现", -100,100,0);
        internal readonly ActionButton reread=new ActionButton("重新读取"),scope=new ActionButton("选区 ▾"),
            pin=new ActionButton("固定对照"),play=new ActionButton("▷  试听"),fit=new ActionButton("适应"),
            next=new ActionButton("换一版"),apply=new ActionButton("写入音高"){Main=true},
            language=new ActionButton("跟随模型 ▾"),reset=new ActionButton("重置");
        readonly Timer debounce=new Timer{Interval=140},clock=new Timer{Interval=30};
        readonly Stopwatch elapsed=new Stopwatch();
        readonly ToolTip hints=new ToolTip{InitialDelay=400,ReshowDelay=100,AutoPopDelay=6000};
        readonly string folder;
        static readonly string[] lang={"","mandarin","japanese","english","cantonese","spanish"};
        static readonly string[] langName={"跟随模型","普通话","日语","英语","粤语","西班牙语"};
        readonly SemaphoreSlim serial=new SemaphoreSlim(1,1);
        internal Response score;
        internal bool writing,reading,stale,generating;
        bool connected,shuttingDown;
        uint seed;
        int langIndex;
        float unit=1,baseScale=1;
        float side,canvasX,canvasWidth,footer,paramsY,chartTop;
        string info="正在连接编辑器…",pinLabel;
        Color infoColor=Look.Soft;
        CancellationTokenSource cancellation;
        SoundPlayer player;
        MemoryStream wave;
        double audioBegin,audioEnd;
        public PitchWindow(string root,Manifest manifest)
        {
            folder=root;bank.Voices=manifest.voices;
            Text=Program.DisplayName+"  ·  HachiShifter 音高生成";
            StartPosition=FormStartPosition.CenterScreen;
            AutoScaleMode=AutoScaleMode.None;DoubleBuffered=true;BackColor=Look.Back;KeyPreview=true;
            using(var screen=Graphics.FromHwnd(IntPtr.Zero))baseScale=Math.Max(.8f,screen.DpiX/96f);
            var area=Screen.FromPoint(MousePosition).WorkingArea;
            baseScale=Math.Min(baseScale,Math.Min((area.Width-36)/900f,(area.Height-65)/600f));
            MinimumSize=new Size((int)(894*baseScale),(int)(596*baseScale));
            ClientSize=new Size(Math.Min(area.Width-32,(int)(1112*baseScale)),Math.Min(area.Height-65,(int)(702*baseScale)));
            if(File.Exists(Path.Combine(root,"flatpitch.ico")))Icon=new Icon(Path.Combine(root,"flatpitch.ico"));
            Controls.AddRange(new Control[]{bank,piano,reread,scope,pin,fit,play,amount,vibrato,expression,reset,language,next,apply});
            bank.Changed=Schedule;vibrato.Changed=Schedule;expression.Changed=Schedule;
            amount.Changed=Mix;
            reread.Click+=(s,e)=>Read("auto");
            scope.Click+=(s,e)=>Choices(scope,new[]{"选中音符","当前整轨"},i=>Read(i==0?"selection":"track"),score==null?-1:score.scope=="track"?1:0);
            language.Click+=(s,e)=>Choices(language,langName,i=>{langIndex=i;language.Text=langName[i]+"  ▾";Schedule();},langIndex);
            next.Click+=(s,e)=>{seed++;Schedule();};
            reset.Click+=(s,e)=>{seed=0;langIndex=0;language.Text="跟随模型  ▾";amount.Value=vibrato.Value=100;expression.Value=0;
                foreach(var dial in new[]{amount,vibrato,expression})dial.Invalidate();Schedule();};
            pin.Click+=(s,e)=>Pin();fit.Click+=(s,e)=>{piano.CursorTime=-1;piano.Fit();};
            play.Click+=(s,e)=>Listen();apply.Click+=(s,e)=>Commit();
            debounce.Tick+=(s,e)=>{debounce.Stop();Generate();};clock.Tick+=(s,e)=>TickAudio();
            hints.SetToolTip(play,"空格试听目标音高。单击图表设置起点，最长 90 秒。");
            hints.SetToolTip(pin,"保留当前曲线，再切换模型对照。对照线不会写入工程。");
            hints.SetToolTip(scope,"选择写入范围。默认跟随当前编辑器选区，未选中音符时读取整轨。");
            hints.SetToolTip(next,"更换种子重新预测。重置可恢复第 1 版。");
            hints.SetToolTip(amount,"相对谱面音高缩放偏差。100% 为模型原始结果。双击或右键可重置。");
            hints.SetToolTip(vibrato,"调整模型的颤音参数，双击或右键可重置。");
            hints.SetToolTip(expression,"调整表现参数，双击或右键可重置。");
            hints.SetToolTip(language,"使用所选语言的默认元音，保留 +、_ 和 ー 连音标记。");
            hints.SetToolTip(apply,"用预览曲线替换目标音符的手动音高。回编辑器后按 Ctrl+Z 一次撤销。");
            Resize+=(s,e)=>Arrange();
            Shown+=(s,e)=>Arrange();
            Arrange();UpdateActions();
        }
        void Choices(Control parent,string[] labels,Action<int> act,int selected)
        {
            var m=new ContextMenuStrip{ShowImageMargin=false,ShowCheckMargin=true,Font=Look.Font(13*unit)};
            for(int i=0;i<labels.Length;i++){
                int row=i;
                var item=new ToolStripMenuItem(labels[i]){Checked=i==selected};
                item.Click+=(s,e)=>act(row);m.Items.Add(item);
            }
            m.Closed+=(s,e)=>m.Dispose();m.Show(parent,0,parent.Height);
        }
        void Arrange()
        {
            if(WindowState==FormWindowState.Minimized || ClientSize.Width<100 || ClientSize.Height<100)return;
            unit=Math.Max(.55f,Math.Min(baseScale,Math.Min(ClientSize.Width/860f,ClientSize.Height/550f)));
            float w=ClientSize.Width/unit,h=ClientSize.Height/unit;
            side=218;canvasX=258;canvasWidth=w-canvasX-20;footer=h-73;paramsY=footer-126;chartTop=171;
            SuspendLayout();
            Action<Control,float,float,float,float> place=(control,x,y,cw,ch)=>{
                if(control is ActionButton)((ActionButton)control).ScaleFactor=unit;
                if(control is Dial)((Dial)control).ScaleFactor=unit;
                control.Bounds=new Rectangle((int)Math.Round(x*unit),(int)Math.Round(y*unit),
                                             (int)Math.Round(cw*unit),(int)Math.Round(ch*unit));
            };
            bank.ScaleFactor=unit;piano.ScaleFactor=unit;
            place(bank,28,114,side-16,h-144);
            place(scope,w-248,77,116,34);place(reread,w-122,77,102,34);
            place(pin,w-289,128,100,32);place(fit,w-181,128,57,32);place(play,w-116,128,96,32);
            place(piano,canvasX,chartTop,canvasWidth,paramsY-chartTop-13);
            float col=(canvasWidth-80)/3;
            place(amount,canvasX+15,paramsY+10,col,50);place(vibrato,canvasX+40+col,paramsY+10,col,50);
            place(expression,canvasX+65+col*2,paramsY+10,col,50);
            place(language,canvasX+65,paramsY+72,126,32);place(next,canvasX+301,paramsY+72,83,32);
            place(reset,w-106,paramsY+72,70,32);place(apply,w-229,h-61,209,43);
            foreach(var b in new[]{language,next,reset})b.BackColor=Look.Panel;
            ResumeLayout(false);Invalidate(true);
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            base.OnPaint(e);
            if(canvasWidth<=0 || unit<=0)return;
            var g=e.Graphics;Look.Init(g);g.ScaleTransform(unit,unit);
            float w=ClientSize.Width/unit,h=ClientSize.Height/unit;
            Look.Box(g,new RectangleF(0,0,w,58),Look.Panel);
            Look.Logo(g,20,12,34);
            Look.Text(g,Program.DisplayName,new RectangleF(63,0,118,58),21,Look.Ink,true);
            Look.Box(g,new RectangleF(178,19,1,20),Look.Line);
            Look.Text(g,"音高生成",new RectangleF(193,0,130,58),14,Look.Soft);
            using(var dot=new SolidBrush(connected?Look.Green:Look.Gold))g.FillEllipse(dot,w-194,25,8,8);
            Look.Text(g,connected?"HachiShifter 已连接":"正在连接 HachiShifter",new RectangleF(w-181,0,161,58),12.5f,Look.Soft,false,1);
            Look.Box(g,new RectangleF(20,74,side,h-94),Look.Panel,12);
            Look.Text(g,"音高模型",new RectangleF(37,78,120,34),14,Look.Ink,true);
            Look.Text(g,bank.Voices.Length+" 组",new RectangleF(163,78,55,34),12,Look.Muted,false,2);
            string caption=score==null?"当前音轨":String.IsNullOrWhiteSpace(score.track)?"未命名音轨":score.track;
            Look.Text(g,caption,new RectangleF(canvasX,66,canvasWidth-250,30),17,Look.Ink,true);
            string detail=score==null?"从打开的工程读取音符":score.mode+"    ·    "+(score.scope=="selection"?"选中":"整轨")+" "+score.targets+" 个音符"+
                (score.skipped>0?"    ·    跳过 "+score.skipped+" 个无音高音符":"")+"    ·    5 ms";
            Look.Text(g,detail,new RectangleF(canvasX,94,canvasWidth-241,23),12.5f,Look.Soft);
            Look.Box(g,new RectangleF(canvasX,142,15,3),Look.Green,1.5f);
            var v=bank.Voices[bank.Selected];
            Look.Text(g,v.code+"  "+v.name,new RectangleF(canvasX+21,123,145,41),13,Look.Ink,true);
            if(piano.Reference!=null)
            {
                Look.Box(g,new RectangleF(canvasX+166,142,15,3),Look.Gold,1.5f);
                Look.Text(g,pinLabel,new RectangleF(canvasX+187,123,canvasWidth-463,41),12.5f,Look.Gold);
            }
            else Look.Text(g,"滚轮缩放  ·  拖动平移",new RectangleF(canvasX+150,123,canvasWidth-433,41),11.5f,Look.Muted);
            Look.Box(g,new RectangleF(canvasX,paramsY,canvasWidth,116),Look.Panel,10);
            Look.Text(g,"元音",new RectangleF(canvasX+18,paramsY+72,46,32),12.5f,Look.Soft);
            Look.Text(g,"第 "+(seed+1)+" 版",new RectangleF(canvasX+210,paramsY+72,85,32),12.5f,Look.Soft,false,1);
            Look.Text(g,info,new RectangleF(canvasX,footer+3,canvasWidth-216,36),12.8f,infoColor);
            Look.Text(g,"写入将替换目标音高，可在编辑器中按 Ctrl+Z 撤销。",new RectangleF(canvasX,footer+32,canvasWidth-219,26),11.5f,Look.Muted);
        }
        void Notice(string value,Color? color=null)
        {
            info=value;infoColor=color??Look.Soft;
            hints.SetToolTip(this,value);Invalidate();
        }
        void UpdateActions()
        {
            bool can=connected && !writing && !reading;
            apply.Enabled=can && !stale && score!=null && !generating && piano.CurveLine!=null;
            apply.Text=writing?"正在写入…":score==null?"写入音高":score.scope=="selection"?"写入选中 "+score.targets+" 个音符":"写入整轨 "+score.targets+" 个音符";
            reread.Enabled=scope.Enabled=can;pin.Enabled=!writing && (piano.Reference!=null || piano.CurveLine!=null);
            play.Enabled=!writing && piano.CurveLine!=null;
            foreach(var c in new Control[]{bank,language,amount,vibrato,expression,reset,next})c.Enabled=!writing;
            scope.Text=score==null?"自动范围  ▾":score.scope=="selection"?"选中音符  ▾":"当前整轨  ▾";
            pin.Text=piano.Reference==null?"固定对照":"取消对照";pin.Active=piano.Reference!=null;
            foreach(Control c in Controls)if(c is ActionButton)c.Invalidate();
            Invalidate();
        }
        protected override bool ProcessCmdKey(ref Message msg,Keys key)
        {
            if(key==Keys.Space){if(play.Enabled)Listen();return true;}
            if(key==(Keys.Control|Keys.Enter)){if(apply.Enabled)Commit();return true;}
            if(key==Keys.F5){if(reread.Enabled)Read("auto");return true;}
            if(key==Keys.Escape){if(player!=null)Stop();else if(!writing)Close();return true;}
            return base.ProcessCmdKey(ref msg,key);
        }
        public void Read(string choice)
        {
            if(writing || reading || shuttingDown)return;
            Stop();Cancel();reading=true;stale=true;
            piano.Empty="正在读取音符…";piano.SetScore(null);score=null;
            Notice("正在读取当前轨道…");UpdateActions();
            try{Send(new {op="capture",scope=choice});}
            catch(Exception ex){reading=false;Notice(ex.Message,Look.Warning);UpdateActions();}
        }
        void Commit()
        {
            if(!apply.Enabled || score==null || piano.CurveLine==null || piano.CurveLine.Score!=score)return;
            Stop();writing=true;UpdateActions();Notice("正在核对工程并写入音高…");
            try{Send(new {op="apply",ticket=score.ticket,confirmed=true,midi=piano.CurveLine.Packed()});}
            catch(Exception ex){writing=false;Notice(ex.Message,Look.Warning);UpdateActions();}
        }
        void Ui(Action action)
        {
            if(IsDisposed || Disposing || !IsHandleCreated)return;
            try{BeginInvoke((Action)(()=>{if(!shuttingDown && !IsDisposed)action();}));}
            catch(InvalidOperationException){}
        }
        public void Receive(Response r){Ui(()=>HandleReply(r));}
        public void Disconnected(string issue)
        {
            Ui(()=>{connected=false;writing=false;Close();});
        }
        internal void HandleReply(Response r)
        {
            connected=true;
            if(r.focus){if(WindowState==FormWindowState.Minimized)WindowState=FormWindowState.Normal;Show();BringToFront();Activate();}
            if(r.kind=="alive")return;
            if(r.kind=="stale")
            {
                if(stale || reading || writing)return;
                stale=true;Cancel();UpdateActions();Notice("编辑器内容或选区已改变，请重新读取。",Look.Gold);return;
            }
            if(r.kind=="error")
            {
                if(r.error=="document"){writing=false;Close();return;}
                stale=true;reading=writing=false;Cancel();
                var text=Errors.Text(r.error);
                if(score==null){piano.Empty=text;piano.Invalidate();}
                Notice(text,Look.Gold);UpdateActions();return;
            }
            if(r.kind=="applied")
            {
                writing=false;stale=true;
                Notice("已写入 "+r.targets+" 个音符。可撤销，或重新读取再调整。",Look.Green);
                UpdateActions();return;
            }
            if(r.kind=="score")
            {
                reading=writing=stale=false;
                score=r;piano.SetScore(r);Schedule();UpdateActions();
            }
        }
        void Cancel()
        {
            debounce.Stop();
            if(cancellation!=null){cancellation.Cancel();cancellation.Dispose();cancellation=null;}
            generating=false;
        }
        void Schedule()
        {
            if(writing)return;
            Stop();Cancel();piano.CurveLine=null;piano.Invalidate();
            if(score!=null && !stale)
            {
                generating=true;Notice("正在预测音高…");debounce.Start();
            }
            UpdateActions();
        }
        async void Generate()
        {
            if(score==null || shuttingDown || stale)return;
            var source=score;
            var cfg=new Settings{Voice=bank.Voices[bank.Selected],Language=langIndex==0?null:lang[langIndex],
                                 Seed=seed,Vibrato=vibrato.Value*.01f,Expression=expression.Value*.01f};
            var tokenSource=cancellation=new CancellationTokenSource();var token=tokenSource.Token;
            try
            {
                var line=await Task.Run(()=>{
                    serial.Wait(token);
                    try{return Pitch.Generate(folder,source,cfg,token);}finally{serial.Release();}
                },token);
                if(shuttingDown || token.IsCancellationRequested || cancellation!=tokenSource || source!=score)return;
                piano.CurveLine=line.Mix(amount.Value*.01f);
                Notice("预览就绪，尚未写入。空格试听，单击曲线可定位。",Look.Green);
            }
            catch(OperationCanceledException){}
            catch(Exception ex){if(!shuttingDown && !token.IsCancellationRequested)Notice(ex.Message,Look.Warning);}
            finally
            {
                if(!shuttingDown && cancellation==tokenSource)
                {
                    generating=false;tokenSource.Dispose();cancellation=null;piano.Invalidate();UpdateActions();
                }
            }
        }
        void Mix()
        {
            Stop();
            if(piano.CurveLine!=null){piano.CurveLine=piano.CurveLine.Mix(amount.Value*.01f);piano.Invalidate();}
        }
        void Pin()
        {
            if(piano.Reference!=null){piano.Reference=null;pinLabel="";}
            else if(piano.CurveLine!=null)
            {
                piano.Reference=piano.CurveLine.Mix(piano.CurveLine.Amount);
                pinLabel=piano.Reference.Config.Voice.code+"  "+piano.Reference.Config.Voice.name+" · "+(piano.Reference.Config.Seed+1);
            }
            piano.Invalidate();UpdateActions();
        }
        void Listen()
        {
            if(player!=null){Stop();return;}
            var line=piano.CurveLine;if(line==null)return;
            var chosen=line.Score.notes.Where(x=>x.target).ToArray();
            double a=chosen.First().start,b=chosen.Max(n=>n.End);
            audioBegin=piano.CursorTime>=a && piano.CursorTime<b?piano.CursorTime:a;
            var first=chosen.First(n=>n.End>audioBegin);
            if(first.start-audioBegin>.3)audioBegin=first.start;
            audioEnd=Math.Min(b,audioBegin+90);
            try{
                wave=Audio.Wave(line,audioBegin,audioEnd);
                player=new SoundPlayer(wave);player.Load();player.Play();
                play.Text="■  停止";elapsed.Restart();clock.Start();TickAudio();
            }catch(Exception ex){Stop();Notice("试听不可用 · "+ex.Message,Look.Warning);}
        }
        void TickAudio()
        {
            piano.Head=audioBegin+elapsed.Elapsed.TotalSeconds;
            if(piano.Head>=audioEnd){Stop();return;}
            if(piano.Head>piano.From+piano.Span || piano.Head<piano.From)piano.From=Math.Max(0,piano.Head-.14*piano.Span);
            piano.Invalidate();
        }
        void Stop()
        {
            clock.Stop();elapsed.Reset();piano.Head=-1;piano.Invalidate();play.Text="▷  试听";
            if(player!=null){player.Stop();player.Dispose();player=null;}
            if(wave!=null){wave.Dispose();wave=null;}
        }
        protected override void OnFormClosed(FormClosedEventArgs e)
        {
            shuttingDown=true;Cancel();Stop();clock.Dispose();debounce.Dispose();hints.Dispose();base.OnFormClosed(e);
        }
    }
}
