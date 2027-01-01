// spv 4f94a7fd3f1c5557d5d14b0e5e62620a1ae253bb31358c2e21a35442b896e946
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

@group(2u) @binding(0u) var shadowMap : texture_depth_2d;

@group(2u) @binding(1u) var shadowSmp : sampler_comparison;

var<private> v : vec4<f32>;

fn main_inner(v_1 : vec3<f32>, v_2 : vec4<f32>) {
  let v_3 = (Light.camPos - v_1);
  let v_4 = length(v_3);
  let v_5 = (v_3 / vec3<f32>(v_4, v_4, v_4));
  let v_6 = v_1.x;
  let v_7 = v_1.z;
  let v_8 = Light.time;
  let v_9 = (v_8 * 0.10000000149011611938f);
  let v_10 = (sin((((v_6 * 0.31000000238418579102f) - (v_7 * 0.27000001072883605957f)) + v_9)) + sin((((v_6 * 0.12999999523162841797f) + (v_7 * 0.21999999880790710449f)) - v_9)));
  let v_11 = ((((v_6 * 1.70000004768371582031f) + (v_7 * 0.89999997615814208984f)) + (v_8 * 1.29999995231628417969f)) + (v_10 * 1.10000002384185791016f));
  let v_12 = ((((v_6 * -0.80000001192092895508f) + (v_7 * 2.09999990463256835938f)) - (v_8 * 1.70000004768371582031f)) - (v_10 * 0.89999997615814208984f));
  let v_13 = ((((v_6 + v_7) * 4.30000019073486328125f) + (v_8 * 2.40000009536743164062f)) + (v_10 * 1.70000004768371582031f));
  let v_14 = clamp(((110.0f - v_4) * 0.01428571436554193497f), 0.0f, 1.0f);
  let v_15 = ((sin(v_11) * clamp((1.14999997615814208984f - (fwidth(v_11) * 1.60000002384185791016f)), 0.0f, 1.0f)) * v_14);
  let v_16 = ((sin(v_12) * clamp((1.14999997615814208984f - (fwidth(v_12) * 1.60000002384185791016f)), 0.0f, 1.0f)) * v_14);
  let v_17 = (((sin(v_13) * clamp((1.14999997615814208984f - (fwidth(v_13) * 1.60000002384185791016f)), 0.0f, 1.0f)) * v_14) * 0.5f);
  let v_18 = normalize(vec3<f32>(((v_15 + v_17) * 0.05999999865889549255f), 1.0f, ((v_16 + v_17) * 0.05999999865889549255f)));
  let v_19 = (v_1.xz + (vec2<f32>(sin((((v_7 * 0.043000001460313797f) + (v_6 * 0.01700000092387199402f)) + v_9)), sin((((v_6 * 0.05099999904632568359f) - (v_7 * 0.01300000026822090149f)) - v_9))) * 11.0f));
  let v_20 = v_19.x;
  let v_21 = v_19.y;
  let v_22 = ((sin((((v_20 * 0.18999999761581420898f) + (v_21 * 0.07000000029802322388f)) + (v_8 * 0.20000000298023223877f))) + sin((((v_20 * -0.05999999865889549255f) + (v_21 * 0.15000000596046447754f)) - (v_8 * 0.30000001192092895508f)))) + sin((((v_20 * 0.10999999940395355225f) - (v_21 * 0.12999999523162841797f)) + v_9)));
  let v_23 = pow((1.0f - clamp(dot(v_18, v_5), 0.0f, 1.0f)), 3.0f);
  let v_24 = pow(clamp(dot(v_18, normalize((Light.sunDir + v_5))), 0.0f, 1.0f), 90.0f);
  let v_25 = transpose(Light.shadowViewProj);
  let v_26 = (v_1 + (vec3<f32>(0.0f, 1.0f, 0.0f) * Light.shadowOffset));
  let v_27 = (vec4<f32>(v_26.x, v_26.y, v_26.z, 1.0f) * v_25);
  let v_28 = clamp((v_27.z - Light.shadowBias), 0.0f, 1.0f);
  var v_29 : f32;
  {
    var v_30 : f32;
    v_30 = 0.0f;
    var v_31 : i32;
    v_31 = -1i;
    loop {
      var v_32 : f32;
      let v_33 = v_31;
      let v_34 = v_30;
      if ((v_33 <= 1i)) {
        var v_35 : f32;
        {
          var v_36 : f32;
          v_36 = v_34;
          var v_37 : i32;
          v_37 = -1i;
          loop {
            let v_38 = v_37;
            let v_39 = v_36;
            if ((v_38 <= 1i)) {
              continue;
            } else {
              v_35 = v_39;
              break;
            }

            continuing {
              v_36 = (v_39 + textureSampleCompareLevel(shadowMap, shadowSmp, (vec2<f32>(((v_27.x * 0.5f) + 0.5f), (0.5f - (v_27.y * 0.5f))) + (vec2<f32>(f32(v_38), f32(v_33)) * Light.shadowTexel)), v_28));
              v_37 = (v_38 + 1i);
            }
          }
        }
        v_32 = v_35;
        continue;
      } else {
        v_29 = v_34;
        break;
      }

      continuing {
        v_30 = v_32;
        v_31 = (v_33 + 1i);
      }
    }
  }
  let v_40 = (v_29 * 0.11111111193895339966f);
  let v_41 = abs(v_27.xy);
  let v_42 = max(smoothstep(0.93999999761581420898f, 1.0f, max(v_41.x, v_41.y)), smoothstep(Light.shadowFadeStart, Light.shadowFadeEnd, v_4));
  let v_43 = mix(1.0f, v_40, (Light.shadowStrength * (1.0f - v_42)));
  let v_44 = (v_24 * v_43);
  let v_45 = ((v_2.xyz * ((0.81999999284744262695f + ((v_15 + v_16) * 0.05000000074505805969f)) + (v_22 * 0.01666666753590106964f))) * mix(0.62000000476837158203f, 1.0f, v_43));
  let v_46 = ((v_23 * 0.55000001192092895508f) * mix(0.60000002384185791016f, 1.0f, v_43));
  let v_47 = (v_44 * 0.55000001192092895508f);
  let v_48 = (mix(v_45, vec3<f32>(0.62000000476837158203f, 0.74000000953674316406f, 0.83999997377395629883f), vec3<f32>(v_46, v_46, v_46)) + vec3<f32>(v_47, v_47, v_47));
  let v_49 = clamp((((v_2.w + (v_23 * 0.30000001192092895508f)) + (v_44 * 0.40000000596046447754f)) + ((1.0f - v_43) * 0.15999999642372131348f)), 0.0f, 1.0f);
  let v_50 = Light.fogStart;
  let v_51 = (clamp(((v_4 - v_50) / max((Light.fogEnd - v_50), 0.00100000004749745131f)), 0.0f, 1.0f) * 0.55000001192092895508f);
  let v_52 = mix(v_48, Light.fogColor, vec3<f32>(v_51, v_51, v_51));
  v = vec4<f32>(v_52.x, v_52.y, v_52.z, v_49);
}

@fragment
fn main(@location(0u) v_53 : vec3<f32>, @location(1u) v_54 : vec4<f32>) -> @location(0u) vec4<f32> {
  main_inner(v_53, v_54);
  return v;
}
