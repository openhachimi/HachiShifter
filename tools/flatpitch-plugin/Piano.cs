using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Linq;
using System.Windows.Forms;

namespace FlatPitch.Hachi
{
    internal sealed class Piano:Control
    {
        public float ScaleFactor=1;
        public Response Score;
        public Curve CurveLine,Reference;
        public string Empty="正在读取编辑器中的音符…";
        public double Head=-1, CursorTime=-1;
        public double From,Span;
        double leftBound,fullSpan=1,dragStart;
        int dragX;
        bool dragged;
        Point? pointer;
        static readonly string[] KeysText={"C","C♯","D","D♯","E","F","F♯","G","G♯","A","A♯","B"};
        static string KeyName(int key){return KeysText[(key%12+12)%12]+(Math.Floor(key/12.0)-1).ToString("0");}
        public Piano(){DoubleBuffered=true;Cursor=Cursors.Cross;TabStop=true;AccessibleName="音高曲线预览";}
        public void SetScore(Response score)
        {
            Score=score;CurveLine=Reference=null;Head=CursorTime=-1;
            if(Score!=null)
            {
                var visible=score.notes.Where(n=>n.target).ToArray();
                var left=visible[0].start;var end=visible.Max(n=>n.End);var margin=Math.Max(.04,(end-left)*.045);
                leftBound=Math.Max(0,left-margin);fullSpan=Math.Max(.3,end+margin-leftBound);
            }
            Fit();
        }
        public void Fit(){From=leftBound;Span=fullSpan;Invalidate();}
        double PanelLeft{get{return 43*ScaleFactor;}}
        double PlotWidth{get{return Math.Max(1,Width-PanelLeft-6*ScaleFactor);}}
        public void Zoom(double ratio,double anchor=.5)
        {
            if(Score==null)return;
            anchor=Math.Max(0,Math.Min(1,anchor));
            var newSpan=Math.Min(fullSpan,Math.Max(.18,Span*ratio));
            From=Math.Max(leftBound,Math.Min(leftBound+fullSpan-newSpan,From+(Span-newSpan)*anchor));
            Span=newSpan;Invalidate();
        }
        protected override void OnMouseWheel(MouseEventArgs e){Zoom(e.Delta>0?.7:1.42,(e.X-PanelLeft)/PlotWidth);}
        protected override void OnMouseDown(MouseEventArgs e)
        {
            if(Score==null)return;
            if(e.Button==MouseButtons.Right){CursorTime=-1;Fit();return;}
            if(e.Button==MouseButtons.Left){Capture=true;Focus();dragX=e.X;dragStart=From;dragged=false;}
        }
        protected override void OnMouseUp(MouseEventArgs e)
        {
            if(!Capture)return;
            Capture=false;Cursor=Cursors.Cross;
            if(!dragged)CursorTime=From+Math.Max(0,Math.Min(1,(e.X-PanelLeft)/PlotWidth))*Span;
            Invalidate();
        }
        protected override void OnMouseMove(MouseEventArgs e)
        {
            if(Score==null)return;
            pointer=e.Location;
            if(Capture && Math.Abs(e.X-dragX)>2)dragged=true;
            if(Capture && dragged)
            {
                Cursor=Cursors.Hand;
                From=Math.Max(leftBound,Math.Min(leftBound+fullSpan-Span,dragStart+(dragX-e.X)*Span/PlotWidth));
            }
            Invalidate();
        }
        protected override void OnMouseLeave(EventArgs e){pointer=null;Invalidate();}
        protected override void OnPaint(PaintEventArgs e)
        {
            var g=e.Graphics;Look.Init(g);var s=ScaleFactor;
            g.Clear(Look.C(0x141a24));
            if(Score==null)
            {
                Look.Text(g,Empty,new RectangleF(12,0,Width-24,Height-26*s),14*s,Look.Soft,false,1);
                Look.Text(g,"在 HachiShifter 中选择单声部音符，再点「重新读取」。",new RectangleF(12,Height/2+5*s,Width-24,32*s),12*s,Look.Muted,false,1);
                return;
            }
            var bottom=Height-26*s;var top=7*s;
            var region=new RectangleF((float)PanelLeft,top,(float)PlotWidth,bottom-top);
            double low=200,high=-100;
            for(int i=0;i<Score.notes.Length;i++)
            {
                var n=Score.notes[i];
                if(n.End<From || n.start>From+Span)continue;
                low=Math.Min(low,n.midi);high=Math.Max(high,n.midi);
                foreach(var data in new[]{CurveLine,Reference})
                {
                    if(data==null || data.Midi[i]==null)continue;
                    foreach(float val in data.Midi[i]){low=Math.Min(low,val);high=Math.Max(high,val);}
                }
            }
            if(low>high){low=55;high=65;}
            double margin=Math.Max(1.35,(9-high+low)*.5);
            low=Math.Floor(low-margin);high=Math.Ceiling(high+margin);
            float dy=region.Height/(float)(high-low+1);
            Func<double,float> X=t=>region.Left+(float)((t-From)/Span*region.Width);
            Func<double,float> Y=m=>top+(float)(high-m+.5)*dy;
            int stride=(int)Math.Max(1,Math.Ceiling(15*s/dy));
            using(var grid=new Pen(Look.C(0x27303c),1))
            {
                for(int key=(int)low;key<=high;key++)
                {
                    var y=Y(key);
                    bool sharp=KeysText[(key%12+12)%12].Length>1;
                    if(sharp)Look.Box(g,new RectangleF(0,y-dy*.5f,Width,dy),Look.C(0x111620));
                    g.DrawLine(grid,0,y+dy*.5f,Width,y+dy*.5f);
                    if(key%stride==0)Look.Text(g,KeyName(key),new RectangleF(0,y-9*s,region.Left-3*s,18*s),10.5f*s,key%12==0?Look.Ink:Look.Muted,false,1);
                }
                double want=Span*80*s/region.Width;
                double gstep=Math.Pow(10,Math.Floor(Math.Log10(want)));
                gstep*=want/gstep<=1?1:want/gstep<=2?2:want/gstep<=5?5:10;
                for(double t=Math.Ceiling(From/gstep)*gstep;t<=From+Span;t+=gstep)
                {
                    float x=X(t);
                    g.DrawLine(grid,x,top,x,bottom);
                    if(x+25*s<Width)
                        Look.Text(g,t.ToString(gstep<.1?"0.00":gstep<1?"0.0":"0")+"s",new RectangleF(x-31*s,bottom,62*s,23*s),10.5f*s,Look.Muted,false,1);
                }
            }
            var saved=g.Save();g.SetClip(region);
            for(int i=0;i<Score.notes.Length;i++)
            {
                var n=Score.notes[i];
                if(n.End<From || n.start>From+Span)continue;
                float x=Math.Max(region.Left-4*s,X(n.start)),x2=Math.Min(region.Right+4*s,X(n.End));
                float w=Math.Max(1,x2-x-1.4f*s),h=Math.Max(3,Math.Min(26*s,dy*.82f));
                var rect=new RectangleF(x,Y(n.midi)-h*.5f,w,h);
                Look.Box(g,rect,n.target?Look.C(0x2b5158):Look.C(0x303a4c),Math.Min(5*s,h*.35f));
                if(h>20*s && w>28*s && !String.IsNullOrWhiteSpace(n.label))
                    Look.Text(g,n.label,new RectangleF(x+3*s,rect.Y-2*s,w-6*s,h*.62f),9.5f*s,n.target?Look.C(0xa6c8d1):Look.Muted);
            }
            foreach(Curve line in new[]{Reference,CurveLine})
            {
                if(line==null)continue;
                bool alt=Object.ReferenceEquals(line,Reference);
                using(var pen=new Pen(alt?Look.Gold:Look.Green,(alt?1.65f:2.25f)*s){LineJoin=LineJoin.Round,StartCap=LineCap.Round,EndCap=LineCap.Round})
                {
                    for(int i=0;i<Score.notes.Length;i++)
                    {
                        var n=Score.notes[i];var m=line.Midi[i];
                        if(m==null || n.End<From || n.start>From+Span)continue;
                        int from=Math.Max(0,(int)Math.Floor((From-n.start)*200)-1);
                        int to=Math.Min(n.count-1,(int)Math.Ceiling((From+Span-n.start)*200)+1);
                        if(to<=from)continue;
                        int every=Math.Max(1,(to-from)/(int)Math.Max(1,region.Width*2));
                        var points=new PointF[(to-from-1)/every+2];int pos=0;
                        for(int k=from;k<to;k+=every)points[pos++]=new PointF(X(n.start+Curve.Local(n,k)),Y(m[k]));
                        points[pos]=new PointF(X(n.start+Curve.Local(n,to)),Y(m[to]));
                        g.DrawLines(pen,points);
                    }
                }
            }
            double cursor=Head>=0?Head:CursorTime;
            if(cursor>=From && cursor<From+Span)
                using(var marker=new Pen(Look.Ink,1.4f*s))g.DrawLine(marker,X(cursor),top,X(cursor),bottom);
            if(pointer.HasValue && !Capture && Head<0 && region.Contains(pointer.Value))
            {
                float x=pointer.Value.X;
                var at=From+(x-region.Left)/region.Width*Span;
                using(var pen=new Pen(Look.Muted,s){DashStyle=DashStyle.Dot})g.DrawLine(pen,x,top,x,bottom);
                var tip=at.ToString("0.000")+" s";
                if(CurveLine!=null)
                {
                    int index=Array.FindIndex(Score.notes,n=>n.target&&n.start<=at&&n.End>at);
                    if(index>=0)
                    {
                        var n=Score.notes[index];double m=Curve.Value(n,CurveLine.Midi[index],at-n.start);
                        tip+="    "+(440*Math.Pow(2,(m-69)/12)).ToString("0.0")+" Hz    "+((m-n.midi)*100).ToString("+0;-0;0")+" ct";
                    }
                }
                float tw=(tip.Contains("Hz")?218:84)*s;
                var bounds=new RectangleF(Math.Max(region.Left+4*s,Math.Min(region.Right-tw-3*s,x+9*s)),top+4*s,tw,26*s);
                Look.Box(g,bounds,Look.Raised,5*s);Look.Text(g,tip,bounds,11.5f*s,Look.Ink,false,1);
            }
            g.Restore(saved);
        }
    }
}
