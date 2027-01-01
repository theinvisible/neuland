// spv 3529c4fb8e8db5565109d20f489846b6539de8f3698c8add9e0c4d9946f272d7
diagnostic(off, derivative_uniformity);

struct S {
  viewProj : mat4x4<f32>,
}

@group(1u) @binding(0u) var<uniform> Scene : S;

var<private> v : vec4<f32>;

var<private> v_1 : vec3<f32>;

var<private> v_2 : vec4<f32>;

var<private> v_3 : vec3<f32>;

var<private> v_4 : vec4<f32>;

fn main_inner(v_5 : vec3<f32>, v_6 : vec4<f32>, v_7 : vec4<f32>, v_8 : vec4<f32>, v_9 : vec4<f32>, v_10 : vec4<f32>, v_11 : vec4<f32>, v_12 : vec4<f32>) {
  let v_13 = vec4<f32>(v_5.x, v_5.y, v_5.z, 1.0f);
  let v_14 = dot(v_8, v_13);
  let v_15 = dot(v_9, v_13);
  let v_16 = dot(v_10, v_13);
  let v_17 = vec3<f32>(v_14, v_15, v_16);
  let v_18 = v_6.xyz;
  let v_19 = v_6.w;
  let v_20 = mix((v_12.xyz * v_18), v_18, vec3<f32>(v_19, v_19, v_19));
  var v_21 : bool;
  if ((v_7.w == 0.0f)) {
    v_21 = (abs(((v_7.x * 255.0f) - 1.0f)) < 0.5f);
  } else {
    v_21 = false;
  }
  let v_22 = v_21;
  let v_23 = v_11.w;
  var v_24 : bool;
  if ((v_23 == 0.0f)) {
    v_24 = any((v_11.xyz > vec3<f32>()));
  } else {
    v_24 = false;
  }
  var v_25 : vec3<f32>;
  if (select(false, v_22, v_24)) {
    v_25 = (v_11.xyz * (dot(v_20, vec3<f32>(0.30000001192092895508f, 0.58999997377395629883f, 0.10999999940395355225f)) * 1.64203608036041259766f));
  } else {
    v_25 = v_20;
  }
  let v_26 = mix(v_25, v_11.xyz, vec3<f32>(v_23, v_23, v_23));
  let v_27 = (vec4<f32>(v_14, v_15, v_16, 1.0f) * transpose(Scene.viewProj));
  let v_28 = select(v_5, v_17, vec3<bool>(v_22, v_22, v_22));
  v = v_27;
  v_1 = v_17;
  v_2 = vec4<f32>(v_26.x, v_26.y, v_26.z, v_12.w);
  v_3 = v_28;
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
fn main(@location(0u) v_29 : vec3<f32>, @location(1u) v_30 : vec4<f32>, @location(2u) v_31 : vec4<f32>, @location(3u) v_32 : vec4<f32>, @location(4u) v_33 : vec4<f32>, @location(5u) v_34 : vec4<f32>, @location(6u) v_35 : vec4<f32>, @location(7u) v_36 : vec4<f32>) -> tint_symbol_1 {
  main_inner(v_29, v_30, v_31, v_32, v_33, v_34, v_35, v_36);
  return tint_symbol_1(v, v_1, v_2, v_3, v_4);
}
