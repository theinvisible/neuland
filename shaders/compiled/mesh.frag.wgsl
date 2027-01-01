// spv 8a8fba855ba5477c78022b0ed8ff9df2266f3cda50a75eab6ebdd2e050d2665f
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

@group(2u) @binding(2u) var matTex : texture_2d_array<f32>;

@group(2u) @binding(3u) var matSmp : sampler;

var<private> v : vec4<f32>;

fn main_inner(v_1 : vec3<f32>, v_2 : vec4<f32>, v_3 : vec3<f32>, v_4 : vec4<f32>) {
  let v_5 = (Light.camPos - v_1);
  let v_6 = cross(dpdx(v_1), dpdy(v_1));
  let v_7 = select(1.0f, -1.0f, (dot(v_6, v_5) < 0.0f));
  let v_8 = (normalize(v_6) * v_7);
  let v_9 = cross(dpdx(v_3), dpdy(v_3));
  let v_10 = dot(v_9, v_9);
  var v_11 : vec3<f32>;
  if ((v_10 > 0.0f)) {
    v_11 = (v_9 * (v_7 / sqrt(v_10)));
  } else {
    v_11 = vec3<f32>(0.0f, 1.0f, 0.0f);
  }
  let v_12 = v_11;
  let v_13 = abs(v_12);
  let v_14 = floor(((v_4.w * 255.0f) + 0.5f));
  let v_15 = (v_14 > 1.5f);
  var v_16 : bool;
  if (v_15) {
    v_16 = (v_14 < 2.5f);
  } else {
    v_16 = false;
  }
  var v_17 : f32;
  if (v_16) {
    let v_18 = v_3.xz;
    let v_19 = dpdx(v_18);
    let v_20 = dpdy(v_18);
    let v_21 = v_4.x;
    let v_22 = v_4.y;
    let v_23 = v_4.z;
    let v_24 = clamp((((1.0f - v_21) - v_22) - v_23), 0.0f, 1.0f);
    var v_25 : f32;
    if ((v_24 > 0.00400000018998980522f)) {
      let v_26 = Light.layerInfo[1i];
      let v_27 = v_26.xy;
      let v_28 = (v_18 * v_27);
      let v_29 = vec3<f32>(v_28.x, v_28.y, 1.0f);
      v_25 = (v_24 * (((textureSampleGrad(matTex, matSmp, v_29.xy, i32(v_29.z), (v_19 * v_27), (v_20 * v_27)).x - 0.5f) * 2.0f) * v_26.z));
    } else {
      v_25 = 0.0f;
    }
    let v_30 = v_25;
    var v_31 : f32;
    if ((v_21 > 0.00400000018998980522f)) {
      let v_32 = Light.layerInfo[2i];
      let v_33 = v_32.xy;
      let v_34 = (v_18 * v_33);
      let v_35 = vec3<f32>(v_34.x, v_34.y, 2.0f);
      v_31 = (v_30 + (v_21 * (((textureSampleGrad(matTex, matSmp, v_35.xy, i32(v_35.z), (v_19 * v_33), (v_20 * v_33)).x - 0.5f) * 2.0f) * v_32.z)));
    } else {
      v_31 = v_30;
    }
    let v_36 = v_31;
    var v_37 : f32;
    if ((v_22 > 0.00400000018998980522f)) {
      let v_38 = Light.layerInfo[3i];
      let v_39 = v_38.xy;
      let v_40 = (v_18 * v_39);
      let v_41 = vec3<f32>(v_40.x, v_40.y, 3.0f);
      v_37 = (v_36 + (v_22 * (((textureSampleGrad(matTex, matSmp, v_41.xy, i32(v_41.z), (v_19 * v_39), (v_20 * v_39)).x - 0.5f) * 2.0f) * v_38.z)));
    } else {
      v_37 = v_36;
    }
    let v_42 = v_37;
    var v_43 : f32;
    if ((v_23 > 0.00400000018998980522f)) {
      let v_44 = Light.layerInfo[4i];
      let v_45 = v_44.xy;
      let v_46 = (v_18 * v_45);
      let v_47 = vec3<f32>(v_46.x, v_46.y, 4.0f);
      v_43 = (v_42 + (v_23 * (((textureSampleGrad(matTex, matSmp, v_47.xy, i32(v_47.z), (v_19 * v_45), (v_20 * v_45)).x - 0.5f) * 2.0f) * v_44.z)));
    } else {
      v_43 = v_42;
    }
    let v_48 = v_43;
    let v_49 = (1.0f - smoothstep(0.5f, 0.77999997138977050781f, v_13.y));
    var v_50 : f32;
    if ((v_49 > 0.00400000018998980522f)) {
      let v_51 = v_3.zy;
      let v_52 = v_3.xy;
      let v_53 = v_13.x;
      let v_54 = smoothstep(0.34999999403953552246f, 0.64999997615814208984f, (v_53 / max((v_53 + v_13.z), 0.00000999999974737875f)));
      let v_55 = dpdx(v_52);
      let v_56 = dpdy(v_52);
      let v_57 = Light.layerInfo[3i];
      let v_58 = v_57.xy;
      let v_59 = (v_52 * v_58);
      let v_60 = vec3<f32>(v_59.x, v_59.y, 3.0f);
      let v_61 = v_57.z;
      let v_62 = (((textureSampleGrad(matTex, matSmp, v_60.xy, i32(v_60.z), (v_55 * v_58), (v_56 * v_58)).x - 0.5f) * 2.0f) * v_61);
      let v_63 = dpdx(v_51);
      let v_64 = dpdy(v_51);
      let v_65 = (v_51 * v_58);
      let v_66 = vec3<f32>(v_65.x, v_65.y, 3.0f);
      v_50 = mix(v_48, mix(v_62, (((textureSampleGrad(matTex, matSmp, v_66.xy, i32(v_66.z), (v_63 * v_58), (v_64 * v_58)).x - 0.5f) * 2.0f) * v_61), v_54), v_49);
    } else {
      v_50 = v_48;
    }
    v_17 = v_50;
  } else {
    let v_67 = v_3.xz;
    var v_68 : vec2<f32>;
    if ((v_14 < 0.5f)) {
      var v_69 : vec2<f32>;
      if ((v_13.y < 0.99000000953674316406f)) {
        let v_70 = normalize(vec3<f32>(v_12.z, 0.0f, -(v_12.x)));
        v_69 = vec2<f32>(dot(v_3, v_70), dot(v_3, cross(v_12, v_70)));
      } else {
        v_69 = v_67;
      }
      v_68 = v_69;
    } else {
      var v_71 : vec2<f32>;
      if ((v_14 > 2.5f)) {
        var v_72 : vec2<f32>;
        if ((v_13.y < 0.69999998807907104492f)) {
          var v_73 : vec2<f32>;
          if ((v_13.x > v_13.z)) {
            v_73 = v_3.zy;
          } else {
            v_73 = v_3.xy;
          }
          v_72 = v_73;
        } else {
          v_72 = v_67;
        }
        v_71 = v_72;
      } else {
        v_71 = v_67;
      }
      v_68 = v_71;
    }
    let v_74 = v_68;
    var v_75 : vec2<f32>;
    if ((v_4.y > 0.5f)) {
      v_75 = v_74.yx;
    } else {
      v_75 = v_74;
    }
    let v_76 = v_75;
    let v_77 = floor(((v_4.x * 255.0f) + 0.5f));
    let v_78 = dpdx(v_76);
    let v_79 = dpdy(v_76);
    let v_80 = Light.layerInfo[i32(v_77)];
    let v_81 = v_80.xy;
    let v_82 = (v_76 * v_81);
    let v_83 = vec3<f32>(v_82.x, v_82.y, v_77);
    v_17 = (((textureSampleGrad(matTex, matSmp, v_83.xy, i32(v_83.z), (v_78 * v_81), (v_79 * v_81)).x - 0.5f) * 2.0f) * v_80.z);
  }
  let v_84 = (v_2.xyz * max((1.0f + (v_17 * Light.detailOn)), 0.0f));
  var v_85 : bool;
  if (v_15) {
    v_85 = (v_14 < 2.5f);
  } else {
    v_85 = false;
  }
  let v_86 = v_85;
  let v_87 = select(0.0f, 1.0f, v_86);
  let v_88 = v_1.y;
  let v_89 = (Light.waterY - v_88);
  let v_90 = (v_87 * clamp((v_88 * -50.0f), 0.0f, 1.0f));
  let v_91 = max((v_87 * clamp((v_89 * 14.0f), 0.0f, 1.0f)), (v_90 * 0.85000002384185791016f));
  let v_92 = normalize(mix(v_8, vec3<f32>(0.0f, 1.0f, 0.0f), vec3<f32>(v_91, v_91, v_91)));
  let v_93 = 0.20000000298023223877f;
  let v_94 = 0.0f;
  let v_95 = -(v_89);
  let v_96 = (v_84 * (1.0f - ((select(0.0f, 0.20000000298023223877f, v_86) * (1.0f - smoothstep(0.0f, 0.04500000178813934326f, v_95))) * step(v_89, 0.0f))));
  let v_97 = length(v_5);
  let v_98 = clamp(dot(v_92, Light.sunDir), 0.0f, 1.0f);
  let v_99 = transpose(Light.shadowViewProj);
  let v_100 = (v_1 + (v_92 * Light.shadowOffset));
  let v_101 = (vec4<f32>(v_100.x, v_100.y, v_100.z, 1.0f) * v_99);
  let v_102 = clamp((v_101.z - Light.shadowBias), 0.0f, 1.0f);
  var v_103 : f32;
  {
    var v_104 : f32;
    v_104 = 0.0f;
    var v_105 : i32;
    v_105 = -1i;
    loop {
      var v_106 : f32;
      let v_107 = v_105;
      let v_108 = v_104;
      if ((v_107 <= 1i)) {
        var v_109 : f32;
        {
          var v_110 : f32;
          v_110 = v_108;
          var v_111 : i32;
          v_111 = -1i;
          loop {
            let v_112 = v_111;
            let v_113 = v_110;
            if ((v_112 <= 1i)) {
              continue;
            } else {
              v_109 = v_113;
              break;
            }

            continuing {
              v_110 = (v_113 + textureSampleCompareLevel(shadowMap, shadowSmp, (vec2<f32>(((v_101.x * 0.5f) + 0.5f), (0.5f - (v_101.y * 0.5f))) + (vec2<f32>(f32(v_112), f32(v_107)) * Light.shadowTexel)), v_102));
              v_111 = (v_112 + 1i);
            }
          }
        }
        v_106 = v_109;
        continue;
      } else {
        v_103 = v_108;
        break;
      }

      continuing {
        v_104 = v_106;
        v_105 = (v_107 + 1i);
      }
    }
  }
  let v_114 = (v_103 * 0.11111111193895339966f);
  let v_115 = abs(v_101.xy);
  let v_116 = max(smoothstep(0.93999999761581420898f, 1.0f, max(v_115.x, v_115.y)), smoothstep(Light.shadowFadeStart, Light.shadowFadeEnd, v_97));
  let v_117 = (v_98 * mix(1.0f, v_114, (Light.shadowStrength * (1.0f - v_116))));
  let v_118 = Light.sunColor;
  let v_119 = v_92.y;
  let v_120 = ((v_119 * 0.5f) + 0.5f);
  let v_121 = (v_96 * ((v_118 * v_117) + mix(Light.groundColor, Light.skyColor, vec3<f32>(v_120, v_120, v_120))));
  let v_122 = mix(0.75999999046325683594f, 1.0f, clamp((v_88 * 2.40000009536743164062f), 0.0f, 1.0f));
  let v_123 = clamp((v_119 * 1.60000002384185791016f), 0.0f, 1.0f);
  let v_124 = (v_121 * mix(v_122, 1.0f, v_123));
  var v_125 : vec3<f32>;
  if ((v_89 > 0.0f)) {
    let v_126 = (v_1.xz * 7.0f);
    let v_127 = Light.time;
    let v_128 = (v_127 * 0.5f);
    let v_129 = (v_126 + (sin(((v_126.yx * 0.43000000715255737305f) + vec2<f32>(v_128, (v_127 * -0.40000000596046447754f)))) * 0.89999997615814208984f));
    let v_130 = v_129.x;
    let v_131 = v_129.y;
    let v_132 = (v_127 * 0.40000000596046447754f);
    let v_133 = 0.0f;
    let v_134 = 1.0f;
    let v_135 = (((v_124 + ((((((v_96 * v_118) * v_117) * (pow(clamp(((1.0f - (abs((sin(((v_130 + (0.34999999403953552246f * v_131)) + (v_127 * 0.60000002384185791016f))) + sin((((v_131 * 0.89999997615814208984f) - (0.30000001192092895508f * v_130)) - v_128)))) * 0.5f)) * (1.0f - (abs((sin((((v_130 * 0.69999998807907104492f) - (0.80000001192092895508f * v_131)) - v_132)) + sin((((v_130 * 0.80000001192092895508f) + (v_131 * 0.60000002384185791016f)) + (v_127 * 0.69999998807907104492f))))) * 0.5f))), 0.0f, 1.0f), 5.0f) * clamp(((1.39999997615814208984f - fwidth(v_130)) - fwidth(v_131)), 0.0f, 1.0f))) * 0.75f) * smoothstep(0.02999999932944774628f, 0.11999999731779098511f, v_89)) * clamp(v_119, 0.0f, 1.0f))) * (1.0f + ((select(1.0f, 0.0f, v_86) * mix(0.94999998807907104492f, 0.25f, v_123)) * smoothstep(0.0f, 0.05999999865889549255f, v_89)))) * exp((vec3<f32>(mix(0.69999998807907104492f, 1.79999995231628417969f, v_87), 0.11999999731779098511f, 0.10000000149011611938f) * v_95)));
    let v_136 = Light.waterDeep;
    let v_137 = (1.0f - exp(-(pow((v_89 * 2.0f), 2.70000004768371582031f))));
    let v_138 = mix(v_135, v_136, vec3<f32>(v_137, v_137, v_137));
    let v_139 = v_1.x;
    let v_140 = v_1.z;
    let v_141 = max(((1.0f - smoothstep(0.0f, (0.02999999932944774628f + (0.01200000010430812836f * sin(((v_127 * 1.89999997615814208984f) + ((v_139 + v_140) * 3.09999990463256835938f))))), v_89)) * 0.85000002384185791016f), (((smoothstep(0.55000001192092895508f, 1.0f, sin((((v_89 * 52.0f) + (v_127 * 1.29999995231628417969f)) + ((sin(((v_139 * 1.70000004768371582031f) + (v_140 * 1.29999995231628417969f))) + sin((((v_139 * 0.60000002384185791016f) - (v_140 * 0.89999997615814208984f)) + v_132))) * 1.39999997615814208984f)))) * (smoothstep(0.01999999955296516418f, 0.05000000074505805969f, v_89) * (1.0f - smoothstep(0.10000000149011611938f, 0.20000000298023223877f, v_89)))) * 0.37999999523162841797f) * v_87));
    v_125 = mix(v_138, vec3<f32>(0.93000000715255737305f, 0.95999997854232788086f, 1.0f), vec3<f32>(v_141, v_141, v_141));
  } else {
    v_125 = v_124;
  }
  let v_142 = v_125;
  let v_143 = Light.fogStart;
  let v_144 = (clamp(((v_97 - v_143) / max((Light.fogEnd - v_143), 0.00100000004749745131f)), 0.0f, 1.0f) * 0.55000001192092895508f);
  let v_145 = mix(v_142, Light.fogColor, vec3<f32>(v_144, v_144, v_144));
  v = vec4<f32>(v_145.x, v_145.y, v_145.z, v_2.w);
}

@fragment
fn main(@location(0u) v_146 : vec3<f32>, @location(1u) v_147 : vec4<f32>, @location(2u) v_148 : vec3<f32>, @location(3u) v_149 : vec4<f32>) -> @location(0u) vec4<f32> {
  main_inner(v_146, v_147, v_148, v_149);
  return v;
}
