"""A local review page built from two controlled renders of every requested layer."""
from __future__ import annotations

import base64
from html import escape
from pathlib import Path
from string import Template

from .. import mesh, texture


def _difference(left, right):
    import numpy as np
    from PIL import Image
    with Image.open(left) as a, Image.open(right) as b:
        if a.size != b.size or a.mode != "RGB" or b.mode != "RGB":
            raise ValueError("两张对照图需要相同尺寸的 RGB 像素")
        delta = np.abs(np.asarray(a, dtype=np.int16) - np.asarray(b, dtype=np.int16))
        return dict(max_channel_delta=int(delta.max()), changed_pixels=int(delta.any(axis=2).sum()),
                    pixels=a.width*a.height)


def _png(path):
    return "data:image/png;base64," + base64.b64encode(path.read_bytes()).decode("ascii")


def _uv_plot(layer):
    x, y = layer["uv_min"]
    u, v = layer["uv_max"]
    # Show the raw unwrapped rectangle, even for UVs outside the primary tile.
    x0, y0, x1, y1 = min(0, x), min(0, y), max(1, u), max(1, v)
    return f"""<svg class="uv" viewBox="{x0} {y0} {x1-x0} {y1-y0}" aria-label="原始 UV 外框与零到一坐标范围">
        <rect width="1" height="1" fill="#26354b" stroke="#71819c" stroke-width=".012"/>
        <path d="M.5 0V1M0 .5H1" stroke="#475978" stroke-width=".008"/>
        <rect x="{x}" y="{y}" width="{u-x}" height="{v-y}" fill="#80dfd768"
              stroke="#95fff2" vector-effect="non-scaling-stroke" stroke-width="1.5"/></svg>"""


def page(work, source, name, report):
    raw = texture.uv_windows(source, (work / "color.dds").read_bytes())
    summary = mesh.summary(source)
    controls, panels = [], []
    for pos, view in enumerate(report["views"]):
        i, = view["layers"]
        left, right = work / f"base-{i}.png", work / f"map-{i}.png"
        diff = _difference(left, right)
        uv, geo = raw["layers"][i], summary["meshes"][i]
        view.update(uv=uv, comparison=diff)
        width, height = view["resolution"]
        su, sv = uv["span_texels"]
        lower, upper = (" / ".join(map(str, uv[key])) for key in ("channel_min", "channel_max"))
        controls.append(f'<button aria-pressed="{str(not pos).lower()}" aria-controls="layer{i}">'
                        f'第 {i} 层 <small>{geo["triangle_count"]:,} 面</small></button>')
        panels.append(f"""
        <section id="layer{i}" {"" if pos == 0 else "hidden"}>
        <article>
          <div class="legend"><span>顶点色</span><small>{view["view"].upper()}　·　{width} × {height}</small><span>顶点色 × 贴图</span></div>
          <div class="stage">
            <div class="frame" style="aspect-ratio:{width}/{height};max-width:{62*width/height:.3f}vh">
              <img alt="第 {i} 层乘入贴图后" src="{_png(right)}">
              <img alt="第 {i} 层原始顶点色" class="base" src="{_png(left)}">
              <div class="cursor" aria-hidden="true"></div>
              <input aria-label="第 {i} 层对照分界" type="range" min="0" max="100" value="50">
            </div>
          </div>
          <div class="jump"><button data-pct="100">只看顶点色</button><button data-pct="50">左右对照</button><button data-pct="0">只看贴图合成</button></div>
        </article>
        <aside>
          <h2>第 {i} 层 <small>{geo["vertex_count"]:,} 点　{geo["triangle_count"]:,} 面</small></h2>
          <div class="window">{_uv_plot(uv)}<div><span>原始 UV 跨度</span><strong>{su:.2f} × {sv:.2f}</strong>纹素</div></div>
          <dl><dt>不同取样位置</dt><dd>{uv["unique_addresses"]:,}</dd>
          <dt>不同颜色值</dt><dd>{uv["unique_values"]:,}</dd>
          <dt>通道最小值</dt><dd>{lower}</dd><dt>通道最大值</dt><dd>{upper}</dd></dl>
          <h3>两张渲染图的差异</h3>
          <dl><dt>变化像素</dt><dd>{diff["changed_pixels"]:,} / {diff["pixels"]:,}</dd>
          <dt>最大通道差</dt><dd>{diff["max_channel_delta"]} / 255</dd></dl>
        </aside></section>""")
    w, h = raw["image_size"]
    template = Path(__file__).with_name("review.html").read_text(encoding="utf-8")
    return Template(template).substitute(
        name=escape(name), texture=escape(report["texture"]["name"]),
        size=f'{w} × {h}　{raw["channels"]}', source=raw["g1em_sha256"][:12],
        dds=raw["dds_sha256"][:12], controls="".join(controls),
        panels="".join(panels)).encode("utf-8")
