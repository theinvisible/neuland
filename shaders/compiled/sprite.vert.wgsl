// spv d9eea7fe2118b7517437ae79cfec940927021b9950f65314953b2cd05dd7aa43
diagnostic(off, derivative_uniformity);

struct S {
  viewport : vec2<f32>,
  pad0 : vec2<f32>,
}

@group(1u) @binding(0u) var<uniform> Uniforms : S;

var<private> v : vec4<f32>;

var<private> v_1 : vec2<f32>;

var<private> v_2 : vec4<f32>;

fn main_inner(v_3 : vec4<f32>, v_4 : vec4<f32>, v_5 : vec4<f32>, v_6 : u32) {
  var v_7 : i32;
  if ((v_6 == 0u)) {
    v_7 = 0i;
  } else {
    var v_8 : bool;
    if ((v_6 != 1u)) {
      v_8 = (v_6 == 4u);
    } else {
      v_8 = true;
    }
    var v_9 : i32;
    if (v_8) {
      v_9 = 1i;
    } else {
      var v_10 : bool;
      if ((v_6 != 2u)) {
        v_10 = (v_6 == 3u);
      } else {
        v_10 = true;
      }
      v_9 = select(3i, 2i, v_10);
    }
    v_7 = v_9;
  }
  let v_11 = bitcast<u32>(v_7);
  let v_12 = vec2<f32>(f32((v_11 & 1u)), f32((v_11 >> 1u)));
  let v_13 = (v_3.xy + (v_12 * v_3.zw));
  let v_14 = vec4<f32>((((v_13.x / Uniforms.viewport.x) * 2.0f) - 1.0f), (1.0f - ((v_13.y / Uniforms.viewport.y) * 2.0f)), 0.0f, 1.0f);
  let v_15 = mix(v_4.xy, v_4.zw, v_12);
  v = v_14;
  v_1 = v_15;
  v_2 = v_5;
}

struct tint_symbol_1 {
  @builtin(position)
  tint_symbol : vec4<f32>,
  @location(0u)
  m : vec2<f32>,
  @location(1u)
  m_1 : vec4<f32>,
}

@vertex
fn main(@location(0u) v_16 : vec4<f32>, @location(1u) v_17 : vec4<f32>, @location(2u) v_18 : vec4<f32>, @builtin(vertex_index) v_19 : u32) -> tint_symbol_1 {
  main_inner(v_16, v_17, v_18, v_19);
  return tint_symbol_1(v, v_1, v_2);
}
