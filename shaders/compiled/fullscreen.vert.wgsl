// spv ba977c63bc0496f98f9d8cdf2d1f5f2ce9aa265f6aac6557193b156e000910e5
diagnostic(off, derivative_uniformity);

var<private> v : vec4<f32>;

var<private> v_1 : vec2<f32>;

fn main_inner(v_2 : u32) {
  let v_3 = f32(((v_2 << 1u) & 2u));
  let v_4 = f32((v_2 & 2u));
  v = vec4<f32>(((v_3 * 2.0f) - 1.0f), (1.0f - (v_4 * 2.0f)), 0.0f, 1.0f);
  v_1 = vec2<f32>(v_3, v_4);
}

struct tint_symbol_1 {
  @builtin(position)
  tint_symbol : vec4<f32>,
  @location(0u)
  m : vec2<f32>,
}

@vertex
fn main(@builtin(vertex_index) v_5 : u32) -> tint_symbol_1 {
  main_inner(v_5);
  return tint_symbol_1(v, v_1);
}
