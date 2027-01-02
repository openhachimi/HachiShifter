using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Windows.Forms;
using System.Linq;
namespace FlatPitch.Hachi
{
    internal static class Look
    {
        public static Color C(int rgb){return Color.FromArgb(255,(rgb>>16)&255,(rgb>>8)&255,rgb&255);}
        public static readonly Color Back=C(0x12161f), Panel=C(0x1a202c), Raised=C(0x242c3a), Line=C(0x303847),
            Ink=C(0xf0f4fa), Soft=C(0xa5b0c3), Muted=C(0x8190a7), Green=C(0x63e3c0), Dark=C(0x102c2a),
            Gold=C(0xffbf78), Warning=C(0xff9e8f), Active=C(0x203e3f), Hover=C(0x2b3545);
        public static Font Font(float px,bool bold=false){return new Font("Microsoft YaHei UI",px,bold?FontStyle.Bold:FontStyle.Regular,GraphicsUnit.Pixel);}
        public static void Init(Graphics g)
        {
            g.SmoothingMode=SmoothingMode.AntiAlias;g.TextRenderingHint=TextRenderingHint.ClearTypeGridFit;
            g.PixelOffsetMode=PixelOffsetMode.HighQuality;
        }
        public static void Box(Graphics g,RectangleF b,Color c,float radius=0)
        {
            using(var brush=new SolidBrush(c))
            {
                if(radius<=0 || b.Width<2*radius || b.Height<2*radius){g.FillRectangle(brush,b);return;}
                using(var p=new GraphicsPath())
                {
                    float d=radius*2;
                    p.AddArc(b.X,b.Y,d,d,180,90);p.AddArc(b.Right-d,b.Y,d,d,270,90);
                    p.AddArc(b.Right-d,b.Bottom-d,d,d,0,90);p.AddArc(b.X,b.Bottom-d,d,d,90,90);
                    p.CloseFigure();g.FillPath(brush,p);
                }
            }
        }
        public static void Text(Graphics g,string s,RectangleF bounds,float px,Color c,bool bold=false,int align=0)
        {
            if(bounds.Width<1 || bounds.Height<1 || String.IsNullOrEmpty(s))return;
            using(var f=Font(px,bold))
            using(var brush=new SolidBrush(c))
            using(var format=new StringFormat(StringFormatFlags.NoWrap))
            {
                format.Alignment=align==1?StringAlignment.Center:align==2?StringAlignment.Far:StringAlignment.Near;
                format.LineAlignment=StringAlignment.Center;
                format.Trimming=StringTrimming.EllipsisCharacter;
                g.DrawString(s,f,brush,bounds,format);
            }
        }
        // The icon builder and the plug-in embed the same transparent master.
        static readonly Lazy<Bitmap> logo=new Lazy<Bitmap>(()=>
        {
            using(var stream=typeof(Look).Assembly.GetManifestResourceStream("FlatPitch.Hachi.Jiedao.png"))
            using(var image=Image.FromStream(stream))
                return new Bitmap(image);
        });
        public static void Logo(Graphics g,float x,float y,float s)
        {
            var saved=g.Save();
            g.InterpolationMode=InterpolationMode.HighQualityBicubic;
            g.DrawImage(logo.Value,new RectangleF(x,y,s,s));
            g.Restore(saved);
        }
    }

    internal sealed class ActionButton:Button
    {
        public bool Main,Active;
        public float ScaleFactor=1;
        public ActionButton(string label)
        {
            Text=label;AccessibleName=label;
            SetStyle(ControlStyles.UserPaint|ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer,true);
            FlatStyle=FlatStyle.Flat;FlatAppearance.BorderSize=0;TabStop=true;Cursor=Cursors.Hand;BackColor=Look.Back;
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g=e.Graphics;Look.Init(g);var k=ScaleFactor;
            g.Clear(BackColor);
            bool hot=Enabled && ClientRectangle.Contains(PointToClient(MousePosition));
            Color fill=Enabled ? (Main?(hot?Look.C(0x88f4d4):Look.Green):Active?Look.Active:hot?Look.Hover:Look.Raised) : Look.C(0x202632);
            Color text=!Enabled?Look.Muted:Main?Look.Dark:Active?Look.Green:Look.Ink;
            var r=new RectangleF(0,0,Width-1,Height-1); Look.Box(g,r,fill,k*7);
            Look.Text(g,Text,r,(Main?14:12.5f)*k,text,Main,1);
            if(Focused && ShowFocusCues)ControlPaint.DrawFocusRectangle(g,Rectangle.Inflate(ClientRectangle,-4,-4),text,fill);
        }
        protected override void OnMouseEnter(EventArgs e){base.OnMouseEnter(e);Invalidate();}
        protected override void OnMouseLeave(EventArgs e){base.OnMouseLeave(e);Invalidate();}
    }

    internal sealed class VoiceList:Control
    {
        public VoiceInfo[] Voices;
        public float ScaleFactor=1;
        public int Selected,HoverIndex=-1;
        public Action Changed;
        public VoiceList()
        {
            DoubleBuffered=true;Cursor=Cursors.Hand;TabStop=true;AccessibleName="音高模型";
            AccessibleRole=AccessibleRole.List;
        }
        int Row(int y){return y<0||y>=Height?-1:y*Voices.Length/Math.Max(1,Height);}
        void Pick(int i)
        {
            if(i<0 || i>=Voices.Length || Selected==i)return;
            Selected=i;Invalidate();Changed?.Invoke();
        }
        protected override bool IsInputKey(Keys key){return key==Keys.Up||key==Keys.Down||base.IsInputKey(key);}
        protected override void OnKeyDown(KeyEventArgs e)
        {
            if(e.KeyCode==Keys.Up)Pick(Selected-1);
            if(e.KeyCode==Keys.Down)Pick(Selected+1);base.OnKeyDown(e);
        }
        protected override void OnMouseMove(MouseEventArgs e){int v=Row(e.Y);if(HoverIndex!=v){HoverIndex=v;Invalidate();}}
        protected override void OnMouseLeave(EventArgs e){HoverIndex=-1;Invalidate();}
        protected override void OnMouseDown(MouseEventArgs e){if(e.Button==MouseButtons.Left){Focus();Pick(Row(e.Y));}}
        protected override void OnPaint(PaintEventArgs e)
        {
            var g=e.Graphics;float s=ScaleFactor;Look.Init(g);g.Clear(Look.Panel);
            float h=Height/(float)Voices.Length;
            for(int i=0;i<Voices.Length;i++)
            {
                var v=Voices[i];var y=i*h;bool sel=i==Selected;
                if(sel||i==HoverIndex)Look.Box(g,new RectangleF(0,y+2*s,Width-1,h-4*s),sel?Look.Active:Look.Raised,8*s);
                if(sel)Look.Box(g,new RectangleF(1*s,y+h*.28f,3*s,h*.44f),Look.Green,1.5f*s);
                Look.Text(g,v.code,new RectangleF(10*s,y,37*s,h),12*s,sel?Look.Green:Look.Muted,true,1);
                Look.Text(g,v.name,new RectangleF(53*s,y,Width-96*s,h),13.5f*s,sel?Look.Green:Look.Ink,sel);
                Look.Text(g,v.language=="mandarin"?"中":v.language=="english"?"英":v.language=="cantonese"?"粤":"日",
                          new RectangleF(Width-34*s,y,23*s,h),11.5f*s,sel?Look.Green:Look.Muted,false,1);
                if(sel && Focused && ShowFocusCues)ControlPaint.DrawFocusRectangle(g,new Rectangle(4,(int)y+4,Width-8,(int)h-8));
            }
        }
    }

    internal sealed class Dial:Control
    {
        public int Value,Low,High,Reset;
        public float ScaleFactor=1;
        public Action Changed;
        public Dial(string label,int min,int max,int value)
        {
            Text=label;Low=min;High=max;Reset=Value=value;DoubleBuffered=true;TabStop=true;Cursor=Cursors.Hand;
            AccessibleRole=AccessibleRole.Slider;AccessibleName=label;
        }
        void Set(int v)
        {
            v=Math.Max(Low,Math.Min(High,v));if(v==Value)return;
            Value=v;Invalidate();Changed?.Invoke();
        }
        void Seek(int x){Set(Low+(int)Math.Round((High-Low)*(x-7*ScaleFactor)/(Width-14*ScaleFactor)));}
        protected override void OnMouseDown(MouseEventArgs e){if(e.Button==MouseButtons.Left){Focus();Capture=true;Seek(e.X);}else if(e.Button==MouseButtons.Right)Set(Reset);}
        protected override void OnMouseMove(MouseEventArgs e){if(Capture && e.Button==MouseButtons.Left)Seek(e.X);}
        protected override void OnMouseUp(MouseEventArgs e){Capture=false;}
        protected override void OnMouseDoubleClick(MouseEventArgs e){Set(Reset);}
        protected override void OnMouseWheel(MouseEventArgs e){Set(Value+Math.Sign(e.Delta)*5);}
        protected override bool IsInputKey(Keys k){return k==Keys.Left||k==Keys.Right||base.IsInputKey(k);}
        protected override void OnKeyDown(KeyEventArgs e)
        {
            if(e.KeyCode==Keys.Left)Set(Value-1);
            if(e.KeyCode==Keys.Right)Set(Value+1);
            if(e.KeyCode==Keys.Home)Set(Reset);base.OnKeyDown(e);
        }
        protected override void OnPaint(PaintEventArgs e)
        {
            var g=e.Graphics;float s=ScaleFactor;Look.Init(g);g.Clear(Look.Panel);
            Look.Text(g,Text,new RectangleF(3*s,1,Width*.55f,22*s),12.5f*s,Look.Soft);
            Look.Text(g,Value+"%",new RectangleF(Width*.5f,1,Width*.5f-2*s,22*s),13*s,Look.Ink,true,2);
            float x=7*s+(Width-14*s)*(Value-Low)/(High-Low),x0=7*s+(Width-14*s)*(-Low)/(High-Low);
            float y=Height-11*s;
            Look.Box(g,new RectangleF(7*s,y-2*s,Width-14*s,4*s),Look.Line,2*s);
            Look.Box(g,new RectangleF(Math.Min(x,x0),y-2*s,Math.Abs(x-x0),4*s),Look.Green,2*s);
            using(var b=new SolidBrush(Look.Green))g.FillEllipse(b,x-6*s,y-6*s,12*s,12*s);
            if(Focused && ShowFocusCues)ControlPaint.DrawFocusRectangle(g,Rectangle.Inflate(ClientRectangle,-1,-1));
        }
    }
}
