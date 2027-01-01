// spv 4379c7cf5772b21631734ae3875777d9ebab8d7c93805f0f58b2566c140ba640
diagnostic(off, derivative_uniformity);

@group(2u) @binding(0u) var maskTex : texture_2d<f32>;

@group(2u) @binding(1u) var maskSmp : sampler;

struct S {
  color : vec4<f32>,
  texel : vec2<f32>,
  radius : f32,
  pad0 : f32,
}

@group(3u) @binding(0u) var<uniform> Outline : S;

var<private> v : vec4<f32>;

fn main_inner(v_1 : vec2<f32>) {
  let v_2 = textureSample(maskTex, maskSmp, v_1).w;
  var v_3 : f32;
  {
    var v_4 : f32;
    v_4 = 0.0f;
    var v_5 : i32;
    v_5 = 0i;
    loop {
      var v_6 : f32;
      let v_7 = v_5;
      let v_8 = v_4;
      if ((v_7 < 12i)) {
        let v_9 = ((f32(v_7) + 0.5f) * 0.52359879016876220703f);
        let v_10 = (vec2<f32>(cos(v_9), sin(v_9)) * Outline.texel);
        let v_11 = (v_10 * Outline.radius);
        let v_12 = max(v_8, textureSample(maskTex, maskSmp, (v_1 + v_11)).w);
        var v_13 : f32;
        if (((v_7 & 1i) == 0i)) {
          v_13 = max(v_12, textureSample(maskTex, maskSmp, (v_1 + (v_11 * 0.5f))).w);
        } else {
          v_13 = v_12;
        }
        v_6 = v_13;
        continue;
      } else {
        v_3 = v_8;
        break;
      }

      continuing {
        v_4 = v_6;
        v_5 = (v_7 + 1i);
      }
    }
  }
  let v_14 = v_3;
  v = (Outline.color * clamp((v_14 - v_2), 0.0f, 1.0f));
}

@fragment
fn main(@location(0u) v_15 : vec2<f32>) -> @location(0u) vec4<f32> {
  main_inner(v_15);
  return v;
}
