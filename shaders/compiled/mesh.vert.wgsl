// spv eb1eda7faa92f20ae36af659d5f4fcc263e201144951463f3c94411ca2af4187
diagnostic(off, derivative_uniformity);

struct S {
  viewProj : mat4x4<f32>,
  anim : vec4<f32>,
}

@group(1u) @binding(0u) var<uniform> Scene : S;

var<private> v : vec4<f32>;

var<private> v_1 : vec3<f32>;

var<private> v_2 : vec4<f32>;

var<private> v_3 : vec3<f32>;

var<private> v_4 : vec4<f32>;

fn main_inner(v_5 : vec3<f32>, v_6 : vec4<f32>, v_7 : vec4<f32>) {
  var v_8 : bool;
  if (((v_7.w * 255.0f) > 2.5f)) {
    v_8 = (v_7.z > 0.0f);
  } else {
    v_8 = false;
  }
  var v_9 : vec3<f32>;
  if (v_8) {
    let v_10 = Scene.anim.x;
    let v_11 = v_5.x;
    let v_12 = v_5.z;
    let v_13 = sin((((v_10 * 0.89999997615814208984f) + (v_11 * 1.29999995231628417969f)) + (v_12 * 0.69999998807907104492f)));
    let v_14 = (v_5.xz + (((vec2<f32>(0.28000000119209289551f, 0.15999999642372131348f) * v_13) + (vec2<f32>(-0.05999999865889549255f, 0.10000000149011611938f) * sin((((v_10 * 1.39999997615814208984f) + (v_12 * 1.89999997615814208984f)) - (v_11 * 0.80000001192092895508f))))) * (v_7.z * 0.40000000596046447754f)));
    v_9 = vec3<f32>(v_14.x, v_5.y, v_14.y);
  } else {
    v_9 = v_5;
  }
  let v_15 = v_9;
  v = (vec4<f32>(v_15.x, v_15.y, v_15.z, 1.0f) * transpose(Scene.viewProj));
  v_1 = v_15;
  v_2 = v_6;
  v_3 = v_5;
  v_4 = v_7;
}

struct tint_symbol_1 {
  @builtin(position)
  tint_symbol : vec4<f32>,
  @location(0u)
  m : vec3<f32>,
  @location(1u)
  m_1 : vec4<f32>,
  @location(2u)
  m_2 : vec3<f32>,
  @location(3u)
  m_3 : vec4<f32>,
}

@vertex
fn main(@location(0u) v_16 : vec3<f32>, @location(1u) v_17 : vec4<f32>, @location(2u) v_18 : vec4<f32>) -> tint_symbol_1 {
  main_inner(v_16, v_17, v_18);
  return tint_symbol_1(v, v_1, v_2, v_3, v_4);
}
