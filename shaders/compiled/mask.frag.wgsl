// spv 75107642810be46b75ed3b1bf4d3406f8a80f56f70859fa9f8e1df1bde7309cc
diagnostic(off, derivative_uniformity);

struct S {
  camPos : vec3<f32>,
  time : f32,
  sunDir : vec3<f32>,
  fogStart : f32,
  fogColor : vec3<f32>,
  fogEnd : f32,
  waterDeep : vec3<f32>,
  waterY : f32,
  sunColor : vec3<f32>,
  shadowStrength : f32,
  skyColor : vec3<f32>,
  shadowTexel : f32,
  groundColor : vec3<f32>,
  shadowOffset : f32,
  shadowFadeStart : f32,
  shadowFadeEnd : f32,
  shadowBias : f32,
  detailOn : f32,
  shadowViewProj : mat4x4<f32>,
  layerInfo : array<vec4<f32>, 32u>,
}

@group(3u) @binding(0u) var<uniform> Light : S;

var<private> v : vec4<f32>;

fn main_inner(v_1 : vec3<f32>) {
  if (((v_1.y - Light.waterY) < 0.0f)) {
    discard;
    return;
  }
  v = vec4<f32>(1.0f);
}

@fragment
fn main(@location(0u) v_2 : vec3<f32>) -> @location(0u) vec4<f32> {
  main_inner(v_2);
  return v;
}
