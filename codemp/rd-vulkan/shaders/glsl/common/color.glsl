#ifndef SHADER_COLOR_GLSL
#define SHADER_COLOR_GLSL

#define CGEN_BAD                        0
#define CGEN_IDENTITY_LIGHTING			1
#define CGEN_IDENTITY					2
#define CGEN_ENTITY						3
#define CGEN_ONE_MINUS_ENTITY			4
#define CGEN_EXACT_VERTEX				5
#define CGEN_VERTEX						6
#define CGEN_ONE_MINUS_VERTEX			7
#define CGEN_WAVEFORM					8
#define CGEN_LIGHTING_DIFFUSE			9
#define CGEN_LIGHTING_DIFFUSE_ENTITY	10
#define CGEN_FOG						11
#define CGEN_CONST						12
#define CGEN_LIGHTMAPSTYLE				13
#define CGEN_DISINTEGRATION_1			14
#define CGEN_DISINTEGRATION_2			15

#define AGEN_LIGHTING_SPECULAR			6
#define AGEN_PORTAL						8

#if defined(SHADER_FRAG)
    #if defined(SHADER_BASE_COLOR)
        void CalcBaseColors( out vec4 color0, out vec4 color1, out vec4 color2, 
                             out vec3 diffuse0, out vec3 diffuse1, out vec3 diffuse2, out vec4 base )
        {
            vec4 texel0, texel1, texel2;

            texel0 = texture(texture0, frag_tex_coord0);
            diffuse0 = texel0.rgb;

            #ifdef USE_FIXED_COLOR
                const vec4 frag_color = vec4(identity_color, identity_color, identity_color, identity_alpha);
                color0 = texel0 * frag_color;
                diffuse0 *= frag_color.rgb; // ~sunny, required?
            #else
            #ifdef USE_CLX_IDENT
                color0 = texel0;
            #else
                color0 = texel0 * frag_color0;
            #endif
            #endif

            // triple-texture with non-identity colors in color1 and color2
            #if defined(USE_TX2)
            #ifdef USE_CL2
                // special blend modes for non-identity colors
                if (tex_mode == 1 || tex_mode == 2)
                {
                    // add
                    texel1 = texture(texture1, frag_tex_coord1);
                    texel2 = texture(texture2, frag_tex_coord2);
                    diffuse1 = texel1.rgb;
                    diffuse2 = texel2.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
                    color2 = texel2;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
                    color2 = texel2 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
                    color2 = texel2 * frag_color2;
            #endif
            #endif
                    base = vec4(color0.rgb + color1.rgb + color2.rgb, color0.a * color1.a * color2.a);
                }
                else if (tex_mode == 3)
                {
                    // modulate by alpha
                    texel1 = texture(texture1, frag_tex_coord1);
                    texel2 = texture(texture2, frag_tex_coord2);
                    diffuse1 = texel1.rgb;
                    diffuse2 = texel2.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
                    color2 = texel2;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
                    color2 = texel2 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
                    color2 = texel2 * frag_color2;
            #endif
            #endif
                    color0 *= color0.a;
                    color1 *= color1.a;
                    color2 *= color2.a;
                    base = vec4(color0.rgb + color1.rgb + color2.rgb, color0.a * color1.a * color2.a);
                }
                else if (tex_mode == 4)
                {
                    // modulate by 1.0-alpha
                    texel1 = texture(texture1, frag_tex_coord1);
                    texel2 = texture(texture2, frag_tex_coord2);
                    diffuse1 = texel1.rgb;
                    diffuse2 = texel2.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
                    color2 = texel2;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
                    color2 = texel2 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
                    color2 = texel2 * frag_color2;
            #endif
            #endif
                    color0 *= 1.0 - color0.a;
                    color1 *= 1.0 - color1.a;
                    color2 *= 1.0 - color2.a;
                    base = vec4(color0.rgb + color1.rgb + color2.rgb, color0.a * color1.a * color2.a);
                }
                else if (tex_mode == 5)
                {
                    // mix by src alpha
                    texel1 = texture(texture1, frag_tex_coord1);
                    texel2 = texture(texture2, frag_tex_coord2);
                    diffuse1 = texel1.rgb;
                    diffuse2 = texel2.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
                    color2 = texel2;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
                    color2 = texel2 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
                    color2 = texel2 * frag_color2;
            #endif
            #endif
                    base = mix(mix(color0, color1, color1.a), color2, color2.a);
                }
                else if (tex_mode == 6)
                {
                    // mix by 1-src alpha
                    texel1 = texture(texture1, frag_tex_coord1);
                    texel2 = texture(texture2, frag_tex_coord2);
                    diffuse1 = texel1.rgb;
                    diffuse2 = texel2.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
                    color2 = texel2;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
                    color2 = texel2 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
                    color2 = texel2 * frag_color2;
            #endif
            #endif
                    base = mix(color2, mix(color1, color0, color1.a), color2.a);
                }
                else if (tex_mode == 7)
                {
                    // 0 + 2x GLS_DSTBLEND_SRC_ALPHA | GLS_SRCBLEND_DST_COLOR
                    texel1 = texture(texture1, frag_tex_coord1);
                    texel2 = texture(texture2, frag_tex_coord2);
                    diffuse1 = texel1.rgb;
                    diffuse2 = texel2.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
                    color2 = texel2;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
                    color2 = texel2 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
                    color2 = texel2 * frag_color2;
            #endif
            #endif
                    base = (color2 + color2.a) * (color1 + color1.a) * color0;
                }
                else
                {
                    // default case, modulate
                    texel1 = texture(texture1, frag_tex_coord1);
                    texel2 = texture(texture2, frag_tex_coord2);
                    diffuse1 = texel1.rgb;
                    diffuse2 = texel2.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
                    color2 = texel2;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
                    color2 = texel2 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
                    color2 = texel2 * frag_color2;
            #endif
            #endif
                    base = color0 * color1 * color2;
                }
            #else
                // triple-texture with identity colors (1.0) in color1 and color2
                if (tex_mode == 1)
                {
                    // add (identity color0 == 1.0)
                    texel1 = texture(texture1, frag_tex_coord1);
                    texel2 = texture(texture2, frag_tex_coord2);
                    diffuse1 = texel1.rgb;
                    diffuse2 = texel2.rgb;
                    color1 = texel1;
                    color2 = texel2;
                    base = vec4(color0.rgb + color1.rgb + color2.rgb, color0.a * color1.a * color2.a);
                }
                else if (tex_mode == 2)
                {
                    // add (color0 != 1.0)
                    texel1 = texture(texture1, frag_tex_coord1);
                    texel2 = texture(texture2, frag_tex_coord2);
                    diffuse1 = texel1.rgb;
                    diffuse2 = texel2.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
                    color2 = texel2;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
                    color2 = texel2 * frag_color;
            #else
                    color1 = texel1 * frag_color0;
                    color2 = texel2 * frag_color0;
            #endif
            #endif
                    base = vec4(color0.rgb + color1.rgb + color2.rgb, color0.a * color1.a * color2.a);
                }
                else
                {
                    // default case, modulate
                    texel1 = texture(texture1, frag_tex_coord1);
                    texel2 = texture(texture2, frag_tex_coord2);
                    diffuse1 = texel1.rgb;
                    diffuse2 = texel2.rgb;
                    color1 = texel1;
                    color2 = texel2;
                    base = color0 * color1 * color2;
                }
            #endif // !USE_CL2

            #elif defined(USE_TX1)
                // double-texture with non-identity colors in color1
            #ifdef USE_CL1
                // special blend modes for non-identity colors
                if (tex_mode == 1 || tex_mode == 2)
                {
                    // add
                    texel1 = texture(texture1, frag_tex_coord1);
                    diffuse1 = texel1.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
            #endif
            #endif
                    base = vec4(color0.rgb + color1.rgb, color0.a * color1.a);
                }
                else if (tex_mode == 3)
                {
                    // modulate by alpha
                    texel1 = texture(texture1, frag_tex_coord1);
                    diffuse1 = texel1.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
            #endif
            #endif
                    color0 *= color0.a;
                    color1 *= color1.a;
                    base = vec4(color0.rgb + color1.rgb, color0.a * color1.a);
                }
                else if (tex_mode == 4)
                {
                    // modulate by 1.0-alpha
                    texel1 = texture(texture1, frag_tex_coord1);
                    diffuse1 = texel1.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
            #endif
            #endif
                    color0 *= 1.0 - color0.a;
                    color1 *= 1.0 - color1.a;
                    base = vec4(color0.rgb + color1.rgb, color0.a * color1.a);
                }
                else if (tex_mode == 5)
                {
                    // mix by src alpha
                    texel1 = texture(texture1, frag_tex_coord1);
                    diffuse1 = texel1.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
            #endif
            #endif
                    base = mix(color0, color1, color1.a);
                }
                else if (tex_mode == 6)
                {
                    // mix by 1-src alpha
                    texel1 = texture(texture1, frag_tex_coord1);
                    diffuse1 = texel1.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
            #endif
            #endif
                    base = mix(color1, color0, color1.a);
                }
                else if (tex_mode == 7)
                {
                    // modulate color1 by color0
                    // modulate color0 by color1.alpha
                    texel1 = texture(texture1, frag_tex_coord1);
                    diffuse1 = texel1.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
            #endif
            #endif
                    base = (color1 + color1.a) * color0;
                }
                else
                {
                    // default case, modulate
                    texel1 = texture(texture1, frag_tex_coord1);
                    diffuse1 = texel1.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
            #else
                    color1 = texel1 * frag_color1;
            #endif
            #endif
                    base = color0 * color1;
                }
            #else
                // double-texture with identity colors (1.0) in color1
                if (tex_mode == 1)
                {
                    // add (identity)
                    texel1 = texture(texture1, frag_tex_coord1);
                    diffuse1 = texel1.rgb;
                    color1 = texel1;
                    base = vec4(color0.rgb + color1.rgb, color0.a * color1.a);
                }
                else if (tex_mode == 2)
                {
                    // add
                    texel1 = texture(texture1, frag_tex_coord1);
                    diffuse1 = texel1.rgb;
            #ifdef USE_CLX_IDENT
                    color1 = texel1;
            #else
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
            #else
                    color1 = texel1 * frag_color0;
            #endif
            #endif
                    base = vec4(color0.rgb + color1.rgb, color0.a * color1.a);
                }
                else
                {
                    // modulate
                    texel1 = texture(texture1, frag_tex_coord1);
                    diffuse1 = texel1.rgb;
            #ifdef USE_FIXED_COLOR
                    color1 = texel1 * frag_color;
            #else
                    color1 = texel1;
            #endif
                    base = color0 * color1;
                }
            #endif // !USE_CL1
            #endif // !USE_TX1
        }
    #endif

	#if defined(USE_VBO_MODEL)
		bool needsShading( in int rgbType )
		{
			return rgbType >= CGEN_LIGHTING_DIFFUSE &&
				   rgbType != CGEN_FOG &&
				   rgbType != CGEN_CONST &&
				   rgbType != CGEN_LIGHTMAPSTYLE;
		}
	#endif

	#if defined(USE_VBO_MODEL) || defined(VK_DLIGHT_GPU)
		float CalcLightAttenuation(float point, float normDist)
		{
			// zero light at 1.0, approximating q3 style
			// also don't attenuate directional light
			float attenuation = ( 0.5 * normDist - 1.5 ) * point + 1.0;
			return clamp( attenuation, 0.0, 1.0 );
		}

		vec3 CalcDynamicLightContribution(in vec3 N, in vec3 viewOrigin, in vec3 viewDir, in vec3 diffuse, in uint light_flags)
		{
			vec3 outColor = vec3(0.0);
			vec3 position = viewOrigin - viewDir;
			vec3 E = normalize(viewDir);

			for (int i = 0; i < u_lights.num_lights; i++) {
				vkUniformLightEntry_t light = u_lights.light[i];
				float radius = light.radius;
				vec3 L = light.origin.xyz - position;
				float sqrLightDist = dot(L, L);
				float radiusSqr = radius * radius;

				if (sqrLightDist >= radiusSqr || sqrLightDist <= 1e-6)
					continue;

				float attenuation = 1.0 - (sqrLightDist / radiusSqr);
				vec3 nL = normalize(L);

				float NL = max(dot(N, nL), 0.0);
				vec3 reflectance = diffuse * NL;

				#if !defined(USE_CLX_IDENT) && defined(USE_VBO_MODEL)
					//if (u_global.bundle[0].alphaGen == AGEN_LIGHTING_SPECULAR) {
					if ((light_flags & LIGHTDEF_USE_SPECULAR) != 0u) {
						vec3 reflected = reflect(-nL, N);
						float specFactor = pow(max(dot(reflected, E), 0.0), 16.0);
						reflectance = diffuse * specFactor;
					}
				#endif

				outColor += light.color * reflectance * attenuation;
			}

			return outColor;
		}
	#endif
#endif

#if defined(SHADER_VERT) && defined(USE_VBO_MODEL)
	vec4 CalcColor( in int index, in vec3 position, in vec3 normal )
	{
		vec4 color = u_global.bundle[index].baseColor;
		// ~sunny, tess.vertexColors is not uploaded to GPU for VBO models.
		// eventually this might be required, unless for VBO models its always identity ..
		//
		// previous behaivior:
		// vec3 _in_color = vec3(0.0); // unused vertColor
	    // vec4 color = u_global.bundle[index].vertColor * _in_color + u_global.bundle[index].baseColor;

		switch ( u_global.bundle[index].rgbGen )
		{
			case CGEN_EXACT_VERTEX:
				color += u_global.bundle[index].vertColor; // white model vertices; preserve explicit alpha
				break;
			case CGEN_VERTEX:
				color += u_global.bundle[index].vertColor; // tr.identityLight, with separately prepared alpha
				break;
			case CGEN_ONE_MINUS_VERTEX:
				color += u_global.bundle[index].vertColor;
				break;
			case CGEN_DISINTEGRATION_1:
			{
				vec3 delta = u_global.disintegration.origin - position;
				float sqrDistance = dot( delta, delta );

				if ( sqrDistance < u_global.disintegration.threshold )
					color *= 0.0;
				else if ( sqrDistance < u_global.disintegration.threshold + 60.0 )
					color *= vec4( 0.0, 0.0, 0.0, 1.0 );
				else if ( sqrDistance < u_global.disintegration.threshold + 150.0 )
					color *= vec4( 0.435295, 0.435295, 0.435295, 1.0 );
				else if ( sqrDistance < u_global.disintegration.threshold + 180.0 )
					color *= vec4( 0.6862745, 0.6862745, 0.6862745, 1.0 );

				return color;
			}
			case CGEN_DISINTEGRATION_2:
			{
				vec3 delta = u_global.disintegration.origin - position;
				float sqrDistance = dot( delta, delta );

				if ( sqrDistance < u_global.disintegration.threshold )
					return vec4(0.0);

				return color;
			}
		}

		switch ( u_global.bundle[index].alphaGen ) {
			case AGEN_LIGHTING_SPECULAR:
			{
				vec3 viewer = normalize( u_entity.localViewOrigin.xyz - position );
				vec3 lightDirection = ( transpose(u_entity.modelMatrix) * vec4( u_entity.localLightOrigin.xyz, 0.0 ) ).xyz;
				vec3 reflected = -reflect( lightDirection, normal );
				color.a = clamp( dot( reflected, normalize( viewer ) ), 0.0, 1.0 );
				color.a *= color.a;
				color.a *= color.a;
				break;
			}
			case AGEN_PORTAL:
			{
				vec3 viewer = normalize( u_entity.localViewOrigin.xyz - position );
				color.a = clamp( length( viewer ) / u_global.portalRange, 0.0, 1.0 );
				break;
			}
		}

		return color;
	}
#endif

#endif
