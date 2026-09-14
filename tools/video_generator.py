#!/usr/bin/env python3
"""Create STM32 D991 VIDEO.BIN resources from images or videos.

The CLI is the canonical interface; ``--gui`` exposes the same options in a
small Tk application. FFmpeg is used for decoding, crop/scale and trimming.
"""
from __future__ import annotations

import argparse
import shutil
import os
import subprocess
import sys
import tempfile
from pathlib import Path

WIDTH, HEIGHT = 192, 63

def bundled_ffmpeg() -> str:
    """Locate the bundled decoder, then fall back to PATH."""
    candidates = []
    if getattr(sys, "frozen", False):
        candidates += [Path(sys._MEIPASS) / "ffmpeg.exe", Path(sys.executable).parent / "ffmpeg.exe"]
    candidates.append(Path(__file__).resolve().parent / "ffmpeg.exe")
    for candidate in candidates:
        if candidate.exists(): return str(candidate)
    return shutil.which("ffmpeg") or "ffmpeg.exe"


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="Generate D991 STM32 VIDEO.BIN")
    p.add_argument("input", nargs="?", type=Path, help="image or video input")
    p.add_argument("output", nargs="?", type=Path, help="output VIDEO.BIN")
    p.add_argument("--ffmpeg", type=Path, default=Path(bundled_ffmpeg()))
    p.add_argument("--fps", type=int, default=30)
    p.add_argument("--threshold", type=int, default=128)
    p.add_argument("--start", type=float, default=0.0, help="trim start seconds")
    p.add_argument("--end", type=float, default=0.0, help="trim end seconds; 0=full")
    p.add_argument("--mode", choices=("fill", "fit", "stretch"), default="fill")
    p.add_argument("--stretch-x", type=float, default=1.0,
                   help="pre-crop horizontal stretch factor (e.g. 1.05)")
    p.add_argument("--stretch-y", type=float, default=1.0,
                   help="pre-crop vertical stretch factor")
    p.add_argument("--crop-x", type=int, default=0)
    p.add_argument("--crop-y", type=int, default=0)
    p.add_argument("--crop-width", type=int, default=0)
    p.add_argument("--crop-height", type=int, default=0)
    p.add_argument("--frames", type=int, default=0)
    p.add_argument("--resource-only", action="store_true")
    p.add_argument("--gui", action="store_true", help="open graphical interface")
    return p


def run_generator(args: argparse.Namespace) -> None:
    if args.input is None or args.output is None:
        raise ValueError("input and output are required")
    if not args.input.exists():
        raise ValueError(f"input does not exist: {args.input}")
    if not 1 <= args.fps <= 60:
        raise ValueError("fps must be between 1 and 60")
    if not 0.5 <= args.stretch_x <= 2.0 or not 0.5 <= args.stretch_y <= 2.0:
        raise ValueError("stretch factors must be between 0.5 and 2.0")
    if not 0 <= args.threshold <= 255:
        raise ValueError("threshold must be between 0 and 255")
    if args.start < 0 or args.end < 0 or (args.end and args.end <= args.start):
        raise ValueError("invalid trim interval")
    ffmpeg = shutil.which(str(args.ffmpeg)) or str(args.ffmpeg)
    tool_dir = Path(__file__).resolve().parent
    converter = tool_dir / "convert_video_resource.py"
    converter_runner = [sys.executable, str(converter)]
    if getattr(sys, "frozen", False):
        bundled_converter = Path(sys.executable).with_name("D991VideoConverter.exe")
        if not bundled_converter.exists():
            raise RuntimeError("缺少内置转换器 D991VideoConverter.exe")
        converter_runner = [str(bundled_converter)]
    packager = tool_dir / "build_video_bin.py"
    packager_runner = [sys.executable, str(packager)]
    if getattr(sys, "frozen", False):
        bundled_packager = Path(sys.executable).with_name("D991VideoPackager.exe")
        if not bundled_packager.exists():
            raise RuntimeError("缺少内置打包器 D991VideoPackager.exe")
        packager_runner = [str(bundled_packager)]
    with tempfile.TemporaryDirectory(prefix="d991_video_") as temp:
        resource = Path(temp) / "resource.bin"
        vf = None
        pre = ""
        if args.stretch_x != 1.0 or args.stretch_y != 1.0:
            pre = f"scale=iw*{args.stretch_x}:ih*{args.stretch_y},"
        if args.mode == "stretch":
            vf = pre + f"scale={WIDTH}:{HEIGHT}"
        elif args.mode == "fit":
            vf = (pre + f"scale={WIDTH}:{HEIGHT}:force_original_aspect_ratio=decrease,"
                  f"pad={WIDTH}:{HEIGHT}:(ow-iw)/2:(oh-ih)/2")
        else:
            vf = (pre + f"scale={WIDTH}:{HEIGHT}:force_original_aspect_ratio=increase,"
                  f"crop={WIDTH}:{HEIGHT}")
        if any((args.crop_width, args.crop_height)):
            if args.crop_width <= 0 or args.crop_height <= 0:
                raise ValueError("crop-width and crop-height must be specified together")
            vf = f"crop={args.crop_width}:{args.crop_height}:{args.crop_x}:{args.crop_y},{vf}"
        cmd = converter_runner + [str(args.input), str(resource),
               "--ffmpeg", ffmpeg, "--threshold", str(args.threshold),
               "--fps", str(args.fps), "--vf", vf]
        if args.start:
            cmd += ["--start", str(args.start)]
        if args.end:
            cmd += ["--end", str(args.end)]
        if args.frames:
            cmd += ["--frames", str(args.frames)]
        try:
            subprocess.run(cmd, check=True, capture_output=True, text=True)
        except subprocess.CalledProcessError as exc:
            detail = (exc.stderr or exc.stdout or "转换器退出失败").strip()
            raise RuntimeError(detail) from exc
        if args.resource_only:
            args.output.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(resource, args.output)
        else:
            try:
                subprocess.run(packager_runner + [str(resource),
                                str(args.output)], check=True, capture_output=True, text=True)
            except subprocess.CalledProcessError as exc:
                raise RuntimeError((exc.stderr or exc.stdout or "打包失败").strip()) from exc


def launch_gui(parser: argparse.ArgumentParser) -> None:
    import tkinter as tk
    from tkinter import filedialog, messagebox
    from tkinter import ttk

    root = tk.Tk(); root.title("D991 视频生成器"); root.geometry("980x650"); root.minsize(900, 600)
    fields = {}
    preview_image = {"value": None}
    preview_label = {"value": None}
    preview_state = {"cap": None, "playing": False, "fps": 25.0, "frames": 0, "updating": False}
    def adapt_frame(frame):
        import cv2
        import numpy as np
        sx = float(fields["stretch_x"].get()) / 100.0; sy = float(fields["stretch_y"].get()) / 100.0
        if sx != 1.0 or sy != 1.0:
            frame = cv2.resize(frame, (max(1, int(frame.shape[1] * sx)), max(1, int(frame.shape[0] * sy))))
        h, w = frame.shape[:2]; target = WIDTH / HEIGHT
        if mode.get() == "fill":
            if w / h > target:
                nw = max(1, int(h * target)); x = max(0, (w - nw) // 2); frame = frame[:, x:x + nw]
            else:
                nh = max(1, int(w / target)); y = max(0, (h - nh) // 2); frame = frame[y:y + nh, :]
        elif mode.get() == "fit":
            scale = min(WIDTH / w, HEIGHT / h); nw, nh = max(1, int(w * scale)), max(1, int(h * scale))
            nw, nh = min(WIDTH, nw), min(HEIGHT, nh)
            frame = cv2.resize(frame, (nw, nh), interpolation=cv2.INTER_AREA)
            canvas = __import__('numpy').full((HEIGHT, WIDTH, 3), 255, dtype=frame.dtype)
            x, y = max(0, (WIDTH - nw) // 2), max(0, (HEIGHT - nh) // 2)
            canvas[y:y + nh, x:x + nw] = frame[:min(nh, HEIGHT-y), :min(nw, WIDTH-x)]
            frame = canvas
        frame = cv2.resize(frame, (WIDTH, HEIGHT), interpolation=cv2.INTER_AREA)
        gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
        mono = np.where(gray >= int(fields["threshold"].get()), 255, 0).astype(np.uint8)
        return cv2.cvtColor(mono, cv2.COLOR_GRAY2RGB)
    def compose_preview(frame):
        import cv2
        import numpy as np
        from PIL import Image, ImageDraw
        original = cv2.cvtColor(frame, cv2.COLOR_BGR2RGB)
        original = cv2.resize(original, (384, 216), interpolation=cv2.INTER_AREA)
        adapted = adapt_frame(frame)
        adapted = cv2.resize(adapted, (768, 252), interpolation=cv2.INTER_NEAREST)
        canvas = np.full((500, 768, 3), 255, dtype=np.uint8)
        canvas[24:240, 0:384] = cv2.resize(original, (384, 216), interpolation=cv2.INTER_AREA)
        canvas[248:500, 0:768] = adapted
        image = Image.fromarray(canvas)
        draw = ImageDraw.Draw(image)
        draw.text((8, 4), "原视频", fill=(0, 0, 0))
        draw.text((8, 242), "处理后固件预览 192x63（二值）", fill=(0, 0, 0))
        return image
    def preview_tick():
        if not preview_state["playing"] or preview_state["cap"] is None: return
        import cv2
        cap = preview_state["cap"]
        ok, frame = cap.read()
        if not ok:
            preview_state["playing"] = False; play_button.configure(text="播放"); return
        try:
            from PIL import Image, ImageTk
            image = compose_preview(frame)
            preview_image["value"] = ImageTk.PhotoImage(image)
            preview_label["value"].configure(image=preview_image["value"], text="")
            position.set(cap.get(1))
            time_text.set(f"{cap.get(1)/preview_state['fps']:.1f} / {preview_state['frames']/preview_state['fps']:.1f} 秒")
        except Exception: pass
        root.after(max(15, int(1000 / preview_state["fps"])), preview_tick)
    def preview_open(path):
        try:
            os.environ.setdefault("OPENCV_FFMPEG_READ_ATTEMPTS", "256")
            os.environ.setdefault("OPENCV_LOG_LEVEL", "ERROR")
            import cv2
            cap = cv2.VideoCapture(str(path))
            if not cap.isOpened(): return
            preview_state.update(cap=cap, playing=False, fps=max(1.0, cap.get(cv2.CAP_PROP_FPS)), frames=max(1, int(cap.get(cv2.CAP_PROP_FRAME_COUNT))))
            position.configure(to=preview_state["frames"]); position.set(0)
            play_button.configure(state="normal", text="播放")
            seek.configure(state="normal")
            preview_seek(0)
        except Exception: pass
    def preview_seek(value):
        try:
            import cv2
            cap = preview_state["cap"]
            if cap is None or preview_state["updating"]: return
            cap.set(1, float(value)); ok, frame = cap.read()
            if ok:
                from PIL import Image, ImageTk
                image = compose_preview(frame)
                preview_image["value"] = ImageTk.PhotoImage(image); preview_label["value"].configure(image=preview_image["value"], text="")
                time_text.set(f"{float(value)/preview_state['fps']:.1f} / {preview_state['frames']/preview_state['fps']:.1f} 秒")
        except Exception as exc:
            preview_label["value"].configure(text=f"预览失败\n{exc}", image="")
    def toggle_play():
        if preview_state["cap"] is None: return
        preview_state["playing"] = not preview_state["playing"]
        play_button.configure(text="暂停" if preview_state["playing"] else "播放")
        if preview_state["playing"]: preview_tick()
    def update_preview(path):
        try:
            from PIL import Image, ImageTk
            image_path = Path(path)
            if not image_path.exists(): return
            ffmpeg = shutil.which(fields.get("ffmpeg", tk.StringVar(value="ffmpeg")).get()) or fields.get("ffmpeg", tk.StringVar(value="ffmpeg")).get()
            with tempfile.TemporaryDirectory(prefix="d991_preview_") as temp:
                png = Path(temp) / "preview.png"
                subprocess.run([ffmpeg, "-y", "-v", "error", "-i", str(image_path), "-frames:v", "1", "-vf", "scale=576:189:force_original_aspect_ratio=decrease,pad=576:189:(ow-iw)/2:(oh-ih)/2", str(png)], check=True)
                image = Image.open(png).convert("RGB")
                preview_image["value"] = ImageTk.PhotoImage(image)
                preview_label["value"].configure(image=preview_image["value"], text="")
        except Exception as exc:
            preview_label["value"].configure(text=f"预览不可用\n{exc}", image="")
    def add_path(parent, row, label, key, save=False):
        var = tk.StringVar(value=""); fields[key] = var
        ttk.Label(parent, text=label).grid(row=row, column=0, padx=8, pady=5, sticky="w")
        ttk.Entry(parent, textvariable=var, width=48).grid(row=row, column=1, padx=4, pady=5)
        def browse():
            value = filedialog.asksaveasfilename(defaultextension=".BIN", filetypes=(("D991 video", "*.BIN"), ("All files", "*.*"))) if save else filedialog.askopenfilename()
            if value:
                var.set(value)
                if key == "input" and preview_label["value"] is not None:
                    if not fields["output"].get(): fields["output"].set(str(Path(value).with_name("VIDEO.BIN")))
                    update_preview(value); preview_open(value)
        ttk.Button(parent, text="选择...", command=browse).grid(row=row, column=2, padx=6)
    left = ttk.Frame(root); left.grid(row=0, column=0, padx=10, pady=8, sticky="nsew")
    root.columnconfigure(0, weight=1); root.rowconfigure(0, weight=1)
    left.columnconfigure(0, weight=1)
    io = ttk.LabelFrame(left, text="1. 选择文件"); io.grid(row=0, column=0, sticky="ew")
    add_path(io, 0, "输入图片或视频", "input")
    add_path(io, 1, "输出固件视频", "output", True)
    add_path(io, 2, "FFmpeg 可执行文件", "ffmpeg")
    fields["ffmpeg"].set(bundled_ffmpeg())
    picture = ttk.LabelFrame(left, text="2. 画面适配到 192 x 63 像素"); picture.grid(row=1, column=0, pady=6, sticky="ew")
    ttk.Label(picture, text="适配方式").grid(row=0, column=0, padx=8, pady=5, sticky="w")
    mode = tk.StringVar(value="fill")
    combo = ttk.Combobox(picture, textvariable=mode, values=("fill", "fit", "stretch"), state="readonly", width=14); combo.grid(row=0, column=1, sticky="w")
    hint = tk.StringVar(value="填满屏幕，超出部分自动裁切")
    ttk.Label(picture, textvariable=hint, foreground="#555").grid(row=0, column=2, padx=8, sticky="w")
    def mode_hint(*_): hint.set({"fill":"填满屏幕，超出部分自动裁切", "fit":"完整保留画面，四周可能留白", "stretch":"直接拉伸到屏幕比例"}[mode.get()])
    mode.trace_add("write", mode_hint)
    for col, key, label in ((0, "stretch_x", "水平拉伸 (%)"), (1, "stretch_y", "垂直拉伸 (%)")):
        ttk.Label(picture, text=label).grid(row=1, column=col * 2, padx=8, pady=5, sticky="w")
        fields[key] = tk.StringVar(value="100"); ttk.Entry(picture, textvariable=fields[key], width=8).grid(row=1, column=col * 2 + 1, sticky="w")
    ttk.Label(picture, text="建议 95 - 105，仅用于减少裁切范围", foreground="#555").grid(row=2, column=0, columnspan=3, padx=8, pady=3, sticky="w")
    timing = ttk.LabelFrame(left, text="3. 剪辑与输出"); timing.grid(row=2, column=0, sticky="ew")
    for col, key, label, default in ((0,"start","开始 (秒)","0"),(1,"end","结束 (秒，0=完整)","0"),(2,"fps","帧率","30"),(3,"threshold","黑白阈值","128")):
        ttk.Label(timing, text=label).grid(row=0, column=col, padx=6, pady=4, sticky="w")
        fields[key] = tk.StringVar(value=default); ttk.Entry(timing, textvariable=fields[key], width=10).grid(row=1, column=col, padx=6, pady=4)
    status = tk.StringVar(value="就绪"); ttk.Label(left, textvariable=status).grid(row=4, column=0, pady=5, sticky="w")
    preview = ttk.LabelFrame(root, text="预览"); preview.grid(row=0, column=1, padx=(0, 10), pady=8, sticky="nsew")
    root.columnconfigure(1, weight=1); preview.rowconfigure(0, weight=1); preview.columnconfigure(0, weight=1)
    preview_label["value"] = ttk.Label(preview, text="选择输入文件后\n这里显示 192 x 63 适配预览", anchor="center", justify="center")
    preview_label["value"].grid(row=0, column=0, padx=12, pady=12, sticky="nsew")
    seek = ttk.Scale(preview, from_=0, to=1, orient="horizontal", command=preview_seek, state="disabled")
    seek.grid(row=1, column=0, padx=12, pady=4, sticky="ew")
    position = seek
    time_text = tk.StringVar(value="0.0 / 0.0 秒")
    ttk.Label(preview, textvariable=time_text).grid(row=2, column=0, pady=2)
    play_button = ttk.Button(preview, text="播放", command=toggle_play, state="disabled")
    play_button.grid(row=3, column=0, pady=8)
    def refresh_adapted_preview():
        try:
            from PIL import Image, ImageTk
            import cv2
            source = Path(fields["input"].get())
            if not source.exists(): raise ValueError("请先选择输入文件")
            if preview_state["cap"] is None:
                preview_open(source)
            cap = preview_state["cap"]
            if cap is None: raise ValueError("无法打开输入视频")
            frame_no = float(position.get())
            cap.set(cv2.CAP_PROP_POS_FRAMES, frame_no)
            ok, frame = cap.read()
            if not ok: raise ValueError("无法读取当前帧")
            image = compose_preview(frame)
            preview_image["value"] = ImageTk.PhotoImage(image)
            preview_label["value"].configure(image=preview_image["value"], text="")
        except Exception as exc:
            preview_label["value"].configure(text=f"预览失败\n{exc}", image="")
    ttk.Button(preview, text="刷新适配预览", command=refresh_adapted_preview).grid(row=4, column=0, pady=5)
    def generate():
        try:
            ns = parser.parse_args([])
            ns.input, ns.output = Path(fields["input"].get()), Path(fields["output"].get())
            ns.ffmpeg, ns.fps = Path(fields["ffmpeg"].get()), int(fields["fps"].get())
            ns.threshold = int(fields["threshold"].get()); ns.start = float(fields["start"].get()); ns.end = float(fields["end"].get())
            ns.stretch_x = float(fields["stretch_x"].get()) / 100.0; ns.stretch_y = float(fields["stretch_y"].get()) / 100.0
            ns.mode = mode.get(); ns.crop_x = ns.crop_y = ns.crop_width = ns.crop_height = ns.frames = 0; ns.resource_only = False
            status.set("生成中..."); root.update_idletasks(); run_generator(ns); status.set("完成")
        except Exception as exc:
            status.set("失败"); messagebox.showerror("生成失败", str(exc))
    ttk.Button(left, text="生成 VIDEO.BIN", command=generate).grid(row=3, column=0, pady=8)
    root.mainloop()


def main() -> int:
    parser = build_parser(); args = parser.parse_args()
    if args.gui or (args.input is None and args.output is None):
        launch_gui(parser); return 0
    try:
        run_generator(args); return 0
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        print(f"error: {exc}", file=sys.stderr); return 2


if __name__ == "__main__":
    raise SystemExit(main())
