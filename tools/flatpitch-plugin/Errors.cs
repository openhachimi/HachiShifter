namespace FlatPitch.Hachi
{
    internal static class Errors
    {
        public static string Text(string key)
        {
            switch(key)
            {
                case "noTrack":return "请先在编辑器中点选一个音轨。";
                case "busy":return "编辑器正在处理工程，请稍后再读。";
                case "readOnly":return "伴奏、参考谱和念白不能写入音高，请选择调音轨。";
                case "singer":return "该轨使用歌手专用音高偏移，请选择 UTAU 或原生调音轨。";
                case "noSelection":return "还没有选中音符。可切换为当前整轨。";
                case "multiTrack":return "选区包含其他轨道，请在同一轨道内选择。";
                case "noPitchedSelection":return "选区里没有可写入的有音高音符。";
                case "noNotes":return "当前轨道还没有旋律，请导入 MIDI 或绘制音符。";
                case "ambiguous":return "音符标识不唯一，已停止写入。";
                case "length":return "单个音符应为 5 毫秒至 50 秒。请缩小选区或拆分长音。";
                case "range":return "音高或时间超出范围，请检查当前轨道。";
                case "large":return "音符过多，请分段选择并预测。";
                case "stale":return "工程、轨道或选区已改变，请重新读取。";
                case "unchanged":return "曲线没有变化，未新增撤销记录。请重新读取。";
                case "rejected":return "编辑器未接受本次音高，请检查音符连接并重新读取。";
                default:return "音高数据无效，未写入工程。请重新读取。";
            }
        }
    }
}
