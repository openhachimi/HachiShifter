using System;
using System.Collections.Concurrent;
using System.Diagnostics;
using System.IO;
using System.IO.Pipes;
using System.Runtime.InteropServices;
using System.Security.AccessControl;
using System.Security.Principal;
using System.Text;
using System.Threading;
using System.Web.Script.Serialization;
using Microsoft.Win32.SafeHandles;

namespace FlatPitch.Hachi
{
    internal sealed class Link : IDisposable
    {
        [DllImport("kernel32.dll",SetLastError=true)]
        static extern bool GetNamedPipeClientProcessId(SafePipeHandle pipe,out uint processId);
        readonly NamedPipeServerStream pipe;
        readonly BlockingCollection<object> pending=new BlockingCollection<object>(8);
        readonly JavaScriptSerializer json=new JavaScriptSerializer{MaxJsonLength=16777216,RecursionLimit=16};
        readonly uint parent;
        readonly Action<Response> receive;
        readonly Action<string> end;
        volatile bool closed;
        public Link(string name,uint pid,Action<Response> onResponse,Action<string> onDisconnect)
        {
            if(!System.Text.RegularExpressions.Regex.IsMatch(name,@"\AHachiFlatPitch-[A-Fa-f0-9]{32}\z")||pid==0)
                throw new InvalidDataException("请从 HachiShifter 的素材文件夹菜单启动。");
            receive=onResponse;end=onDisconnect;parent=pid;
            var security=new PipeSecurity();
            security.SetAccessRuleProtection(true,false);
            security.AddAccessRule(new PipeAccessRule(WindowsIdentity.GetCurrent().User,PipeAccessRights.FullControl,AccessControlType.Allow));
            pipe=new NamedPipeServerStream(name,PipeDirection.InOut,1,PipeTransmissionMode.Byte,PipeOptions.Asynchronous,
                                           32768,32768,security);
        }
        public void Start()
        {
            var t=new Thread(Loop){IsBackground=true,Name="FlatPitch Hachi channel"};
            t.Start();
        }
        public void Send(object command)
        {
            if(closed || !pending.TryAdd(command))throw new InvalidOperationException("编辑器连接已关闭或正在忙，请重新打开。");
        }
        byte[] Read(int n)
        {
            var data=new byte[n];int offset=0;
            while(offset<n){
                int got=pipe.Read(data,offset,n-offset);
                if(got<=0)throw new EndOfStreamException();
                offset+=got;
            }
            return data;
        }
        Response Call(object request)
        {
            var bytes=Encoding.UTF8.GetBytes(json.Serialize(request));
            if(bytes.Length>2400000)throw new InvalidDataException("此次写入过长，请选择更短的乐句。");
            pipe.Write(BitConverter.GetBytes(bytes.Length),0,4);pipe.Write(bytes,0,bytes.Length);
            pipe.Flush();
            int n=BitConverter.ToInt32(Read(4),0);
            if(n<1 || n>16777216)throw new InvalidDataException("编辑器响应过长。");
            var response=json.Deserialize<Response>(Encoding.UTF8.GetString(Read(n)));
            if(response==null || response.kind==null)throw new InvalidDataException("响应格式无法识别。");
            return response;
        }
        void Loop()
        {
            string message=null;
            try
            {
                var connection=pipe.BeginWaitForConnection(null,null);
                using(var ready=connection.AsyncWaitHandle)
                {
                    if(!ready.WaitOne(24000))throw new TimeoutException("连接编辑器超时，请重新打开插件。");
                    pipe.EndWaitForConnection(connection);
                }
                uint pid;
                if(!GetNamedPipeClientProcessId(pipe.SafePipeHandle,out pid)||pid!=parent)
                    throw new InvalidDataException("连接的编辑器窗口不匹配。");
                while(!closed)
                {
                    object command;
                    if(!pending.TryTake(out command,500))command=new {op="ping"};
                    var response=Call(command);
                    if(response.kind!="alive" || response.focus)receive(response);
                }
            }
            catch(EndOfStreamException){}
            catch(IOException){}
            catch(ObjectDisposedException){}
            catch(Exception ex){message=ex.Message;}
            finally{if(!closed)end(message);}
        }
        public void Dispose()
        {
            closed=true;
            pipe.Dispose();
        }
    }
}
