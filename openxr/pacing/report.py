#!/usr/bin/env python3
"""Generate a self-contained offline pacing report from bench.py results."""
import argparse
import json
import math
from pathlib import Path
from statistics import median

PATHS = (("gles", "OpenGL ES"), ("pixel", "Pixel 1 Vulkan"))
COLUMNS = [
    "Panel",
    "Graphics",
    "Duration",
    "Returns",
    "FPS",
    "Median",
    "P95",
    "P99",
    "Peak",
    "Over 1.5×",
    "Stale/s",
]


def load(root, api, name, hz):
    path = root / (api + str(hz))
    if not (path / "result.json").is_file():
        return None
    result = json.loads((path / "result.json").read_text())
    rows = [
        dict(t.split("=", 1) for t in line.split())
        for line in (path / "frames.log").read_text().splitlines()
        if line.strip()
    ]
    rows.sort(key=lambda r: int(r["n"]))
    # Match bench.py's cut at the first batch boundary at least 10 s in.
    start = int(rows[0]["ns"])
    first = next(i for i, r in enumerate(rows) if int(r["ns"]) - start >= 10**10)
    start = int(rows[first]["ns"])
    n = int(rows[first]["n"])
    count = int(result["frames"])
    end = first + count // 60
    if not count or count % 60 or end >= len(rows) or result["hz"] != hz:
        raise ValueError(f"Incomplete or inconsistent result in {path}")
    readings = [
        r for r in json.loads((path / "monitor.json").read_text()) if n <= r["n"] <= n + count
    ]
    if (
        not readings
        or len(readings) != result.get("panel_samples", len(readings))
        or any(r["hz"] != hz for r in readings)
    ):
        raise ValueError(f"Panel monitoring disagrees with result in {path}")
    duration = (int(rows[end]["ns"]) - start) / 1e9
    if round(duration, 3) != result["seconds"] or round(count / duration, 3) != result["fps"]:
        raise ValueError(f"Timing disagrees with result in {path}")
    bins = [[] for _ in range(math.ceil(duration))]
    long, all_ms = [], []
    previous = 0
    for r in rows[first + 1 : end + 1]:
        us = list(map(int, r["us"].split(",")))
        stop = int(r["ns"]) - start
        delta = stop - previous
        total = sum(us)
        n += 60
        if (
            int(r["n"]) != n
            or float(r["hz"]) != hz
            or len(us) != 60
            or min(us) <= 0
            or abs(total * 1000 - delta) > 60 * 501
        ):
            raise ValueError(f"Invalid interval batch at {n} in {path}")
        # Re-anchor every batch to the measured clock to avoid microsecond rounding drift.
        offset = 0
        for dt in us:
            offset += dt
            ns = previous + round(delta * offset / total)
            ms = dt / 1000
            bins[(ns - 1) // 10**9].append(ms)
            all_ms.append(ms)
            if ms > (1000 / hz) * 1.5:
                long.append([round(ns / 1e9, 5), ms])
        previous = stop
    p = sorted(all_ms)
    stats = [median(p), p[(95 * count - 1) // 100], p[(99 * count - 1) // 100], p[-1], len(long)]
    for k, v in zip(("median_ms", "p95_ms", "p99_ms", "max_ms", "over_1_5_periods"), stats):
        if not math.isclose(v, result[k], abs_tol=0.00051):
            raise ValueError(f"{path} has an inconsistent {k}")
    per_second = [
        (
            [
                len(b),
                round(median(b), 4),
                sorted(b)[(99 * len(b) - 1) // 100],
                sum(x > (1000 / hz) * 1.5 for x in b),
            ]
            if b
            else [0, None, None, 0]
        )
        for b in bins
    ]
    cells = [
        f"{hz} Hz",
        name,
        f"{duration:.2f} s",
        f"{count:,}",
        f"{count/duration:.2f}",
        *(f"{x:.3f}" for x in stats[:4]),
        f"{len(long):,}",
        f"{float(result['stale_per_s']):.3f}",
    ]
    temps = [float(x["battery_c"]) for x in readings]
    note = f"{len(readings)} panel checks · Battery {min(temps):.1f}–{max(temps):.1f} °C"
    note += f" · Early/s {float(result['early_per_s']):.3f} · Tears/s {float(result['tears_per_s']):.3f}"
    if result.get("max_throttled", 0):
        note += " · Throttling reported"
    return dict(hz=hz, name=name, span=duration, cells=cells, note=note, bins=per_second, long=long)


PAGE = r"""<!doctype html>
<html lang="en">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Oculus Go · Stereo frame pacing</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#f3f5f7;color:#102834;font:15px/1.55 -apple-system,BlinkMacSystemFont,"Segoe UI",sans-serif;font-variant-numeric:tabular-nums}
main{max-width:1160px;margin:auto;padding:38px 3.5% 50px}header,.bar,.readout,.legend{display:flex;align-items:center;justify-content:space-between;gap:12px;flex-wrap:wrap}
h1,h2,h3,p{margin:0}h1{font-size:clamp(29px,4.7vw,46px);letter-spacing:-.045em;font-weight:680;margin:2px 0;line-height:1.2}h2{font-size:21px;letter-spacing:-.025em}h3{font-size:17px}
p,small,.sub{color:#485d69}.eyebrow{color:#026764;font-size:12px;letter-spacing:.11em;font-weight:750;text-transform:uppercase}
section{margin-top:30px}.card,article,details{background:#fff;border:1px solid #d6dfe3;border-radius:14px;overflow:hidden}button{font:inherit;color:#164256;font-size:13px;font-weight:600;cursor:pointer;background:white;border-radius:8px;padding:7px 12px;border:1px solid #c5d4da}button:hover{background:#e1efee}
table{border-collapse:collapse;width:100%;font-size:14px;white-space:nowrap;text-align:right}th,td{padding:13px 10px;border-bottom:1px solid #e4ebee}th{background:#153441;color:white;font-weight:580;font-size:13px}th:first-child,td:first-child{text-align:left;padding-left:18px}th:last-child,td:last-child{padding-right:18px}td:nth-child(2),th:nth-child(2){text-align:left;font-weight:620}tbody tr:last-child td{border:none}
.card{margin:12px 0}.legend{justify-content:flex-start;font-size:13px;color:#304c57;gap:20px;margin:9px 0 14px}.legend span:before{display:inline-block;content:"";width:21px;border-top:3px solid var(--ink);vertical-align:middle;margin-right:6px}.legend .dot:before{border:none;border-radius:50%;background:#b3372a;width:8px;height:8px}.legend .dash:before{border-top:2px dashed #47626d}
.p50{--ink:#00726f;color:var(--ink)}.p99{--ink:#6846a8;color:var(--ink)}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(380px,100%),1fr));gap:14px}
article{padding:15px 19px}.readout{font-size:13px;border-top:1px solid #e4ebee;padding:11px 0 3px;gap:4px 9px}.readout b{font-weight:650}.plot{height:184px;position:relative;margin:22px 11px 32px 46px;cursor:crosshair;touch-action:pan-y}
svg{width:100%;height:100%;overflow:visible;display:block}.plot span{position:absolute;color:#526774;font-size:11px}.yt{right:calc(100% + 8px);transform:translateY(-50%)}.xt{top:calc(100% + 6px);transform:translateX(-50%);white-space:nowrap}.cursor{position:absolute;inset:0 auto 0 0;width:1px;background:#163341;pointer-events:none}
.scrub{display:flex;align-items:center;gap:15px;margin:15px 4px 0}input{flex:1;min-width:62px;accent-color:#066a65;cursor:pointer}output{font-weight:620;min-width:76px;text-align:right}.sub,small{font-size:13px}
details{margin-top:23px;padding:13px 18px}summary{cursor:pointer;font-weight:640}details p{font-size:14px;margin-top:10px;max-width:92ch}button:focus-visible,input:focus-visible,summary:focus-visible{outline:3px solid #1f73a7;outline-offset:4px}
@media(max-width:950px){table,tbody{display:block}thead{position:absolute;clip-path:inset(100%)}tbody{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(323px,100%),1fr))}tr{display:grid;grid-template-columns:repeat(3,1fr);border:1px solid #e4ebee;padding:8px}td,td:first-child,td:last-child{display:block;border:none;padding:5px 7px;text-align:left}td:nth-child(2){grid-column:span 2}td:before{content:attr(data-label);display:block;font-size:11px;color:#526774}td:nth-child(-n+2){color:#006361;font-weight:650}td:nth-child(-n+2):before{display:none}}
@media(max-width:500px){main{padding-top:24px}article{padding:13px}section{margin-top:20px}.legend{gap:5px 13px}.scrub{gap:5px}.plot{height:165px}.readout{display:grid;grid-template-columns:auto auto}.bar{gap:5px}button{padding:4px 8px}}
@media print{body{background:white}button,input,.cursor,.scrub,.readout{display:none}section,article{break-inside:avoid}.grid{grid-template-columns:1fr 1fr}th{color:black;background:none}main{padding:0}}
</style>
<main>
<header><div><div class="eyebrow">Oculus Go &nbsp; / &nbsp; OpenXR &nbsp; / &nbsp; hello_xr</div>
<h1>Stereo frame pacing</h1><p>Time between successful VrApi stereo submission returns, in milliseconds.</p></div>
<button id="save" type="button">Save per-second CSV</button></header>
<section><h2>Measured runs</h2><div class="card"><table aria-label="Submission timing and frame statistics">__TABLE__</table></div>
<p class="sub">FPS counts successful stereo submissions per second. Stale/s is the mean of VrApi’s stale-frame rate samples. These measurements cannot establish GPU time or panel scanout.</p></section>
<noscript><style>#save{display:none}</style><p>Enable JavaScript for interactive charts and CSV export.</p></noscript>
<div id="rates"></div>
<details open><summary>How to read this report</summary>
<p>The VrApi counters describe delivery to the compositor. Early/s counts frames delivered a whole refresh early. Tears/s is the sampled tear rate per eye. Neither measures motion-to-photon latency.</p>
<p>The charts group intervals by the second in which each submission returned. The last bin may be shorter. The cursor starts at the largest one-second P99 for that refresh rate. Explore a chart by pointing at it or use the slider and arrow keys. Each pair shares the same time and interval scales. Axis ranges may differ between refresh rates.</p>
<p>Half the intervals are at or below the median. P95 and P99 use nearest rank. In a one-second window with fewer than 100 returns, P99 equals the largest interval. The summary uses percentiles across the whole measured run. A long gap alone cannot establish a dropped display frame.</p>
<p>The first ten seconds and the remainder of the warm-up batch are excluded. Microsecond intervals are aligned to the monotonic timestamp at each 60-return batch boundary. Panel checks and battery temperatures are periodic samples from the measured window. The horizontal target is one nominal display period.</p>
</details></main>
<script>
const runs=__RUNS__, $=s=>document.querySelector(s);
function chartSet(hz){
 const list=runs.filter(r=>r.hz===hz), T=1000/hz, N=Math.max(...list.map(r=>r.bins.length)), span=Math.max(...list.map(r=>r.span));
 let lo=T,hi=T;
 for(const r of list)for(const b of r.bins)if(b[0]){lo=Math.min(lo,b[1]);hi=Math.max(hi,b[2])}
 const step=Math.max(.5,Math.ceil((hi-lo)*1.2)/4);
 lo=Math.max(0,Math.floor((lo-.14*step)/step)*step);
 const ticks=Math.max(3,Math.ceil((hi-lo)/step+.15));hi=lo+step*ticks;
 const center=(i,d)=>i+Math.min(1,d-i)/2, x=t=>t*1000/span,y=v=>(hi-v)*200/(hi-lo),fmt=v=>v==null?'—':v.toFixed(3);
 const sec=document.createElement('section');
 sec.innerHTML='<div class="bar"><h2>'+hz+' Hz</h2><span class="sub">'+T.toFixed(2)+' ms per display period</span></div>'+
 '<div class="legend"><span class="p50">Median</span><span class="p99">P99</span><span class="dash">Target</span><span class="dot">Over '+(T*1.5).toFixed(2)+' ms</span></div>'+
 '<div class="grid"></div><div class="scrub"><label for="s'+hz+'">Elapsed time</label><input id="s'+hz+'" type="range" min="0" max="'+(N-1)+'" value="0"><output for="s'+hz+'"></output></div>';
 $('#rates').appendChild(sec);
 const slider=sec.querySelector('input'),cards=[];
 for(const run of list){
  const card=document.createElement('article');cards.push(card);
  card.innerHTML='<h3>'+run.name+'</h3><small>'+run.note+'</small><div class="plot" role="img" aria-label="'+run.name+', '+hz+' Hz. Per-second median and P99 in milliseconds. '+run.long.length+' long intervals."></div><div class="readout"></div>';
  sec.querySelector('.grid').appendChild(card);
  const plot=card.querySelector('.plot');let svg='',labels='';
  const line=(a,b,c,d,color,attr='')=>'<line x1="'+a+'" y1="'+b+'" x2="'+c+'" y2="'+d+'" stroke="'+color+'" vector-effect="non-scaling-stroke" '+attr+'/>';
  for(let i=0;i<=ticks;i++){
   const v=lo+i*step; svg+=line(0,y(v),1000,y(v),'#dee6ea');
   labels+='<span class="yt" style="top:'+y(v)/2+'%">'+v+'</span>';
  }
  const spacing=Math.max(1,Math.round(span/20)*5);
  for(let i=0;i<span-.7*spacing;i+=spacing)labels+='<span class="xt" style="left:'+x(i)/10+'%">'+i+' s</span>';
  labels+='<span class="xt" style="left:100%">'+Number(span.toFixed(1))+' s</span>';
  svg+=line(0,y(T),1000,y(T),'#47626d','stroke-dasharray="5 4" stroke-width="1.4"');
  for(const col of [2,1]){
   let d='',move=true;
   run.bins.forEach((b,i)=>{if(!b[0]){move=true;return} d+=(move?'M':'L')+x(center(i,run.span)).toFixed(2)+' '+y(b[col]).toFixed(2);move=false});
   svg+='<path d="'+d+'" fill="none" stroke="'+(col===1?'#00726f':'#6846a8')+'" vector-effect="non-scaling-stroke" stroke-linejoin="round" stroke-width="2"/>';
  }
  for(const [t,ms] of run.long)svg+=line(x(t),y(ms),x(t),y(ms)+.05,'#b3372a','stroke-linecap="round" stroke-width="6"');
  plot.innerHTML='<svg viewBox="0 0 1000 200" preserveAspectRatio="none" aria-hidden="true">'+svg+'</svg>'+labels+'<i class="cursor"></i>';
  function point(e){const box=plot.getBoundingClientRect();slider.value=Math.floor((e.clientX-box.left)/box.width*span);update()}
  plot.onpointermove=plot.onpointerdown=point;
 }
 function update(){
  const i=Number(slider.value),label=i+'–'+Number(Math.min(span,i+1).toFixed(2))+' s';
  sec.querySelector('output').textContent=label;
  const descriptions=list.map((r,j)=>{
   const b=r.bins[i],card=cards[j];card.querySelector('.cursor').style.left=x(center(i,span))/10+'%';
   card.querySelector('.readout').innerHTML=b&&b[0]?'<b class="p50">Median '+fmt(b[1])+' ms</b><b class="p99">P99 '+fmt(b[2])+' ms</b><span>'+b[0]+' returns</span><span>'+b[3]+' long</span>':'No returns';
   return r.name+' '+Array.from(card.querySelector('.readout').childNodes).map(el=>el.textContent).join(', ');
  });
  slider.setAttribute('aria-valuetext',label+'. '+descriptions.join('. '));
 }
 let peak=0;
 for(const r of list)r.bins.forEach((b,i)=>{if(b[2]>peak){peak=b[2];slider.value=i}});
 slider.oninput=update;update();
}
for(const hz of new Set(runs.map(r=>r.hz)))chartSet(hz);
$('#save').onclick=()=>{
 const csv=['hz,graphics,bin_start_s,returns,median_ms,p99_ms,over_1_5_periods'];
 for(const r of runs)r.bins.forEach((b,i)=>csv.push([r.hz,r.name,i,...b].join(',')));
 const link=document.createElement('a');link.href=URL.createObjectURL(new Blob([csv.join('\r\n')],{type:'text/csv'}));
 link.download='go-frame-pacing.csv';link.click();setTimeout(()=>URL.revokeObjectURL(link.href),1000);
};
</script></html>"""


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("data", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    runs = [load(args.data, api, name, hz) for hz in (60, 72) for api, name in PATHS]
    runs = [r for r in runs if r]
    if not runs:
        cli.error("No completed result.json files")
    if args.output.suffix.lower() != ".html":
        cli.error("Expected an .html output file")
    # Keep the summary usable in previews where inline scripts are disabled.
    head = "".join(f'<th scope="col">{c}</th>' for c in COLUMNS)
    rows = [
        "".join(f'<td data-label="{c}">{v}</td>' for c, v in zip(COLUMNS, r.pop("cells")))
        for r in runs
    ]
    table = (
        f"<thead><tr>{head}</tr></thead><tbody>"
        + "".join(f"<tr>{r}</tr>" for r in rows)
        + "</tbody>"
    )
    html = PAGE.replace("__RUNS__", json.dumps(runs, allow_nan=False, separators=(",", ":")))
    args.output.write_text(html.replace("__TABLE__", table), encoding="utf-8")
    print(f"Wrote {args.output} with {len(runs)} measured run(s)")


if __name__ == "__main__":
    main()
