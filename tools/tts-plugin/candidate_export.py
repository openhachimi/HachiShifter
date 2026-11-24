"""Candidate crop export UI migration, retaining existing synthesis and crop processing."""
PATCHES = [('        button(r,"试听平调",lambda:self.action("flat"));button(r,"停止",app.stop_audio)',
  '        button(r,"停止",app.stop_audio)'),
 ('        button(r,"应用裁剪",lambda:self.action("apply"));button(r,"导出平调 WAV…",lambda:self.action("export"))',
  '        '
  'button(r,"应用裁剪",lambda:self.action("apply"));button(r,"导出裁剪到文件夹…",lambda:self.action("export_crop"))'),
 ('            if dirty or not r.get("flat"):',
  '            required="raw" if what in ("raw","export_crop","send_raw") else "flat"\n'
  '            if dirty or not r.get(required) or not Path(r[required]).is_file():'),
 ('        if what=="export":\n'
  '            path=filedialog.asksaveasfilename(parent=self.win,title="导出恒定音高 '
  'WAV",initialfile=Path(r["flat"]).name,defaultextension=".wav",filetypes=[("WAV 音频","*.wav")])\n'
  '            if path and Path(path).resolve()!=Path(r["flat"]).resolve():shutil.copyfile(r["flat"],path)\n'
  '            return',
  '        if what=="export_crop":\n'
  '            folder=filedialog.askdirectory(parent=self.win,title="导出裁剪到文件夹",mustexist=True,\n'
  '                                           initialdir=getattr(self,"export_folder",str(Path.home())))\n'
  '            if not folder:return\n'
  '            self.export_folder=folder\n'
  '            source=Path(r["raw"])\n'
  '            # Export the same unflattened WAV used by crop preview, with margins.\n'
  '            # Exclusive creation preserves every existing file, even on a collision.\n'
  '            index=0\n'
  '            while True:\n'
  '                target=Path(folder)/(source.name if index==0 else '
  'f"{source.stem}_{index}{source.suffix}")\n'
  '                try:\n'
  '                    stream=target.open("xb")\n'
  '                    break\n'
  '                except FileExistsError:index+=1\n'
  '            try:\n'
  '                with stream,source.open("rb") as original:shutil.copyfileobj(original,stream)\n'
  '            except Exception:\n'
  '                target.unlink(missing_ok=True)\n'
  '                raise\n'
  '            self.status.set(f"裁剪已导出：{target}")\n'
  '            return')]

def upgrade(text):
    if 'if what=="export_crop":' in text:
        return text
    for before,after in PATCHES:
        if text.count(before)!=1:
            raise ValueError("Unsupported candidate export UI; original was not changed.")
        text=text.replace(before,after,1)
    return text
