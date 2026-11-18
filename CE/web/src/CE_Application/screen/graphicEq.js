export const graphicBands = {
  4: [120,450,2200,6500],
  8: [63,125,250,500,1000,2000,4000,8000],
  16: [25,40,63,100,160,250,400,630,1000,1600,2500,4000,6300,10000,12500,16000],
  32: [16,20,25,32,40,50,63,80,100,125,160,200,250,315,400,500,630,800,1000,1250,1600,2000,2500,3150,4000,5000,6300,8000,10000,12500,16000,20000],
};

export function resizeCurve(curve, from, to) {
  const source = graphicBands[from];
  return graphicBands[to].map(hz => {
    const hi = source.findIndex(f => f >= hz);
    if (hi < 0) return curve.at(-1);
    if (!hi) return curve[0];
    const t = Math.log(hz / source[hi-1]) / Math.log(source[hi] / source[hi-1]);
    return Math.round(2*(curve[hi-1]+t*(curve[hi]-curve[hi-1])))/2;
  });
}
