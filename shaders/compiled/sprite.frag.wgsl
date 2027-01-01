// spv 72f2f6b82e2ae1476d04d397ed5c92ab074dc403b07a10948fbbf74a548b6d4c
diagnostic(off, derivative_uniformity);

@group(2u) @binding(0u) var atlasTex : texture_2d<f32>;

@group(2u) @binding(1u) var atlasSmp : sampler;

var<private> v : vec4<f32>;

fn main_inner(v_1 : vec2<f32>, v_2 : vec4<f32>) {
  v = (textureSample(atlasTex, atlasSmp, v_1) * v_2);
}

@fragment
fn main(@location(0u) v_3 : vec2<f32>, @location(1u) v_4 : vec4<f32>) -> @location(0u) vec4<f32> {
  main_inner(v_3, v_4);
  return v;
}
