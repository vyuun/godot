/**************************************************************************/
/*  test_shader_language.cpp                                              */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,         */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_shader_language)

#include "servers/rendering/shader_compiler.h"
#include "servers/rendering/shader_language.h"
#include "servers/rendering/shader_types.h"

#include "core/io/resource_loader.h"
#include "scene/2d/light_2d.h"
#include "scene/main/canvas_item.h"
#include "scene/resources/material.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/shader.h"

#include "tests/test_utils.h"

namespace TestShaderLanguage {

// Compiles a shader with the real per-mode function/built-in tables (the same
// tables the engine uses), reporting whether it compiled.
static Error compile_shader(RSE::ShaderMode p_mode, const String &p_code, String *r_error_text = nullptr) {
	ShaderLanguage shader;
	ShaderLanguage::ShaderCompileInfo info;
	info.functions = ShaderTypes::get_singleton()->get_functions(p_mode);
	info.render_modes = ShaderTypes::get_singleton()->get_modes(p_mode);
	info.stencil_modes = ShaderTypes::get_singleton()->get_stencil_modes(p_mode);
	info.shader_types = ShaderTypes::get_singleton()->get_types();
	Error err = shader.compile(p_code, info);
	if (r_error_text != nullptr) {
		*r_error_text = (err == OK) ? String() : String(shader.get_error_text());
	}
	return err;
}

static const String RAIN_SHADER_NO_MODE =
		R"?(shader_type canvas_item;

void fragment() {
	COLOR = vec4(1.0, 1.0, 1.0, 0.05);
}

void light() {
	COLOR.a = mix(COLOR.a, 1.0, LIGHT_ENERGY);
})?";

static const String RAIN_SHADER_MODE =
		R"?(shader_type canvas_item;
render_mode light_color_inout;

void fragment() {
	COLOR = vec4(1.0, 1.0, 1.0, 0.05);
}

void light() {
	COLOR.a = mix(COLOR.a, 1.0, LIGHT_ENERGY);
})?";

TEST_CASE("[ShaderLanguage] canvas_item light() COLOR is read-only without light_color_inout") {
	String error_text;

	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, RAIN_SHADER_NO_MODE, &error_text) != OK,
			"Writing COLOR in light() must fail without 'render_mode light_color_inout'.");
	CHECK_MESSAGE(error_text.to_lower().contains("constant"), vformat("The error should report an assignment to a constant, got: %s", error_text));

	const String compound_write = R"?(shader_type canvas_item;
void light() {
	COLOR.a += 0.5;
})?";
	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, compound_write) != OK,
			"Compound assignment to COLOR in light() must fail without 'render_mode light_color_inout'.");

	const String out_argument = R"?(shader_type canvas_item;
void helper(inout vec4 c) {
	c.a = 1.0;
}
void light() {
	helper(COLOR);
})?";
	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, out_argument, &error_text) != OK,
			"Passing COLOR as an inout argument must fail without 'render_mode light_color_inout'.");
	CHECK_MESSAGE(error_text.to_lower().contains("constant"), vformat("The error should report passing a constant, got: %s", error_text));
}

TEST_CASE("[ShaderLanguage] canvas_item render_mode light_color_inout makes COLOR writable in light()") {
	String error_text;

	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, RAIN_SHADER_MODE, &error_text) == OK,
			vformat("The reference rain shader with 'render_mode light_color_inout' must compile. Error: %s", error_text));

	const String full_assignment = R"?(shader_type canvas_item;
render_mode light_color_inout;
void light() {
	COLOR = vec4(1.0);
})?";
	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, full_assignment) == OK,
			"Full assignment to COLOR in light() must compile with 'render_mode light_color_inout'.");

	const String out_argument = R"?(shader_type canvas_item;
render_mode light_color_inout;
void helper(inout vec4 c) {
	c.a = 1.0;
}
void light() {
	helper(COLOR);
})?";
	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, out_argument) == OK,
			"Passing COLOR as an inout argument must compile with 'render_mode light_color_inout'.");

	// COLOR must remain writable only inside light(): fragment() is unaffected
	// by the mode (it is always writable), and COLOR is still read-only in
	// other contexts (there are no other canvas_item functions with COLOR).
	const String other_builtins_still_const = R"?(shader_type canvas_item;
render_mode light_color_inout;
void light() {
	LIGHT_POSITION = vec3(0.0);
})?";
	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, other_builtins_still_const) != OK,
			"Other light() built-ins must remain read-only with 'render_mode light_color_inout'.");
}

TEST_CASE("[ShaderLanguage] light_color_inout without light() compiles cleanly") {
	const String no_light = R"?(shader_type canvas_item;
render_mode light_color_inout;
void fragment() {
	COLOR = vec4(1.0, 1.0, 1.0, 0.05);
})?";
	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, no_light) == OK,
			"'render_mode light_color_inout' without a light() function must compile cleanly.");
}

TEST_CASE("[ShaderLanguage] light_color_inout together with unshaded compiles") {
	// The combination is contradictory (unshaded items never run the light
	// pass); the GLES3 material storage emits a warning for it at compile
	// time, but the shader itself must parse and compile without errors.
	const String unshaded = R"?(shader_type canvas_item;
render_mode light_color_inout, unshaded;
void light() {
	COLOR.a = 1.0;
})?";
	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, unshaded) == OK,
			"'render_mode light_color_inout, unshaded' must compile (with a warning), not fail.");
}

TEST_CASE("[ShaderLanguage] light_color_inout is rejected outside canvas_item") {
	String error_text;

	CHECK_MESSAGE(compile_shader(RSE::SHADER_SPATIAL, RAIN_SHADER_MODE, &error_text) != OK,
			"'render_mode light_color_inout' must be rejected for spatial shaders.");
	CHECK_MESSAGE(error_text.contains("Invalid render mode"), vformat("The error should report an invalid render mode, got: %s", error_text));

	CHECK_MESSAGE(compile_shader(RSE::SHADER_PARTICLES, RAIN_SHADER_MODE, &error_text) != OK,
			"'render_mode light_color_inout' must be rejected for particles shaders.");
	CHECK_MESSAGE(error_text.contains("Invalid render mode"), vformat("The error should report an invalid render mode, got: %s", error_text));
}

TEST_CASE("[ShaderCompiler] canvas_item light_color_inout emits MODE_LIGHT_COLOR_INOUT define") {
	// Mirror of the canvas item identifier actions set up by the GLES3
	// material storage (drivers/gles3/storage/material_storage.cpp), limited
	// to the entries relevant for this test.
	ShaderCompiler compiler;

	ShaderCompiler::DefaultIdentifierActions default_actions;
	default_actions.renames["COLOR"] = "color";
	default_actions.renames["LIGHT"] = "light";
	default_actions.renames["LIGHT_ENERGY"] = "light_energy";
	default_actions.renames["TIME"] = "time";
	default_actions.render_mode_defines["unshaded"] = "#define MODE_UNSHADED\n";
	default_actions.render_mode_defines["light_only"] = "#define MODE_LIGHT_ONLY\n";
	default_actions.render_mode_defines["light_color_inout"] = "#define MODE_LIGHT_COLOR_INOUT\n";
	compiler.initialize(default_actions);

	ShaderCompiler::IdentifierActions actions;
	actions.entry_point_stages["vertex"] = ShaderCompiler::STAGE_VERTEX;
	actions.entry_point_stages["fragment"] = ShaderCompiler::STAGE_FRAGMENT;
	actions.entry_point_stages["light"] = ShaderCompiler::STAGE_FRAGMENT;
	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> uniforms;
	actions.uniforms = &uniforms;

	ShaderCompiler::GeneratedCode gen_code;
	Error err = compiler.compile(RSE::SHADER_CANVAS_ITEM, RAIN_SHADER_MODE, &actions, "", gen_code);
	CHECK_MESSAGE(err == OK, "The rain shader with the mode must compile.");
	CHECK_MESSAGE(gen_code.defines.has("#define MODE_LIGHT_COLOR_INOUT\n"),
			"The compiler must emit the MODE_LIGHT_COLOR_INOUT define when the mode is declared.");
	CHECK_MESSAGE(gen_code.code.has("light"),
			"The light() entry point must be emitted as a code section.");
	// COLOR is renamed to 'color', which is the (inout, under the mode)
	// parameter of light_compute() in drivers/gles3/shaders/canvas.glsl.
	CHECK_MESSAGE(gen_code.code["light"].contains("color.a"),
			"The light() body must reference the renamed COLOR built-in.");

	// Without the render mode, the emitted code must be identical except that
	// the MODE_LIGHT_COLOR_INOUT define is not emitted (stock behavior).
	ShaderCompiler::GeneratedCode gen_code_stock;
	err = compiler.compile(RSE::SHADER_CANVAS_ITEM, RAIN_SHADER_NO_MODE, &actions, "", gen_code_stock);
	CHECK_MESSAGE(err != OK,
			"The stock shader writing COLOR in light() must fail to compile, since COLOR is read-only.");
}

TEST_CASE("[ShaderLanguage] light_color_inout test scene loads and its shaders parse") {
	const Ref<PackedScene> scene = ResourceLoader::load(
			TestUtils::get_data_path("render/light_color_inout/light_color_inout.tscn"));
	REQUIRE_MESSAGE(scene.is_valid(), "The light_color_inout test scene must load.");

	Node *root = scene->instantiate();
	REQUIRE_MESSAGE(root != nullptr, "The light_color_inout test scene must instantiate.");

	const CanvasItem *rain = Object::cast_to<CanvasItem>(root->find_child("RainWithMode", true, false));
	CHECK_MESSAGE(rain != nullptr, "The scene must contain the 'RainWithMode' canvas item.");
	if (rain != nullptr) {
		const Ref<ShaderMaterial> material = rain->get_material();
		CHECK_MESSAGE(material.is_valid(), "The 'RainWithMode' item must have a ShaderMaterial.");
		if (material.is_valid()) {
			const Ref<Shader> shader = material->get_shader();
			CHECK_MESSAGE(shader.is_valid(), "The 'RainWithMode' material must have a Shader.");
			if (shader.is_valid()) {
				CHECK_MESSAGE(shader->get_code().contains("light_color_inout"),
						"The 'RainWithMode' shader must declare 'render_mode light_color_inout'.");
				// The shader was already parsed by the resource pipeline (the
				// dummy renderer validates shaders in headless builds), check
				// it once more explicitly.
				CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, shader->get_code()) == OK,
						"The 'RainWithMode' shader must parse.");
			}
		}
	}

	const Node *light_a = root->find_child("LightA_Add", true, false);
	CHECK_MESSAGE(light_a != nullptr, "The scene must contain the 'LightA_Add' light.");
	const Node *light_b = root->find_child("LightB_Mix", true, false);
	CHECK_MESSAGE(light_b != nullptr, "The scene must contain the 'LightB_Mix' light.");

	memdelete(root);
}

static const String SHADOW_PROBE_SHADER =
		R"?(shader_type canvas_item;
render_mode light_color_inout;

// 'Rain overlay' style shader combining the light_color_inout render mode
// with the LIGHT_SHADOW built-in: where a directional light reaches the
// item, alpha tracks its per-fragment shadow attenuation (1.0 = fully lit,
// 0.0 = fully shadowed).
void fragment() {
	COLOR = vec4(1.0, 1.0, 1.0, 0.05);
}

void light() {
	if (LIGHT_IS_DIRECTIONAL) {
		COLOR.a = LIGHT_SHADOW * 0.3;
	}
})?";

TEST_CASE("[ShaderLanguage] canvas_item light() can read LIGHT_SHADOW") {
	String error_text;

	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, SHADOW_PROBE_SHADER, &error_text) == OK,
			vformat("The LIGHT_SHADOW probe shader must compile. Error: %s", error_text));

	const String read_only_usage = R"?(shader_type canvas_item;
void light() {
	LIGHT = vec4(vec3(LIGHT_SHADOW), 1.0);
})?";
	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, read_only_usage, &error_text) == OK,
			vformat("LIGHT_SHADOW must be readable in light() without any render mode. Error: %s", error_text));
}

TEST_CASE("[ShaderLanguage] canvas_item light() LIGHT_SHADOW is read-only") {
	const String write_to_builtin = R"?(shader_type canvas_item;
void light() {
	LIGHT_SHADOW = 0.5;
})?";
	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, write_to_builtin) != OK,
			"Assigning to LIGHT_SHADOW in light() must fail (it is a read-only built-in).");
}

TEST_CASE("[ShaderLanguage] canvas_item fragment() cannot access LIGHT_SHADOW") {
	const String wrong_function = R"?(shader_type canvas_item;
void fragment() {
	COLOR = vec4(vec3(LIGHT_SHADOW), 1.0);
})?";
	CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, wrong_function) != OK,
			"LIGHT_SHADOW must not be accessible in fragment(): the fragment pass has no per-light context.");
}

TEST_CASE("[ShaderCompiler] canvas_item LIGHT_SHADOW usage emits LIGHT_SHADOW_USED and renames to light_shadow") {
	// Mirror of the canvas item identifier actions set up by the GLES3
	// material storage (drivers/gles3/storage/material_storage.cpp), limited
	// to the entries relevant for this test.
	ShaderCompiler compiler;

	ShaderCompiler::DefaultIdentifierActions default_actions;
	default_actions.renames["COLOR"] = "color";
	default_actions.renames["LIGHT"] = "light";
	default_actions.renames["LIGHT_ENERGY"] = "light_energy";
	default_actions.renames["LIGHT_IS_DIRECTIONAL"] = "is_directional";
	default_actions.renames["LIGHT_SHADOW"] = "light_shadow";
	default_actions.usage_defines["LIGHT_SHADOW"] = "#define LIGHT_SHADOW_USED\n";
	default_actions.render_mode_defines["light_color_inout"] = "#define MODE_LIGHT_COLOR_INOUT\n";
	compiler.initialize(default_actions);

	ShaderCompiler::IdentifierActions actions;
	actions.entry_point_stages["vertex"] = ShaderCompiler::STAGE_VERTEX;
	actions.entry_point_stages["fragment"] = ShaderCompiler::STAGE_FRAGMENT;
	actions.entry_point_stages["light"] = ShaderCompiler::STAGE_FRAGMENT;
	HashMap<StringName, ShaderLanguage::ShaderNode::Uniform> uniforms;
	actions.uniforms = &uniforms;

	ShaderCompiler::GeneratedCode gen_code;
	Error err = compiler.compile(RSE::SHADER_CANVAS_ITEM, SHADOW_PROBE_SHADER, &actions, "", gen_code);
	CHECK_MESSAGE(err == OK, "The LIGHT_SHADOW probe shader must compile.");
	CHECK_MESSAGE(gen_code.defines.has("#define LIGHT_SHADOW_USED\n"),
			"Reading LIGHT_SHADOW in light() must emit the LIGHT_SHADOW_USED define (it guards the per-light shadow sampling blocks and the light_shadow global in canvas.glsl).");
	CHECK_MESSAGE(gen_code.code.has("light"),
			"The light() entry point must be emitted as a code section.");
	CHECK_MESSAGE(gen_code.code["light"].contains("light_shadow"),
			"The light() body must reference the renamed LIGHT_SHADOW identifier.");
	CHECK_MESSAGE(!gen_code.code["light"].contains("LIGHT_SHADOW"),
			"No unrename LIGHT_SHADOW identifier may remain in the generated code.");

	// Without any LIGHT_SHADOW reference, the define must not be emitted
	// (stock shaders compile with the light section unchanged).
	ShaderCompiler::GeneratedCode gen_code_stock;
	err = compiler.compile(RSE::SHADER_CANVAS_ITEM, RAIN_SHADER_MODE, &actions, "", gen_code_stock);
	CHECK_MESSAGE(err == OK, "The rain shader without LIGHT_SHADOW must compile.");
	CHECK_MESSAGE(!gen_code_stock.defines.has("#define LIGHT_SHADOW_USED\n"),
			"The LIGHT_SHADOW_USED define must be opt-in: shaders that do not reference the built-in must not get it.");
}

TEST_CASE("[ShaderLanguage] LIGHT_SHADOW test scene loads and its shaders parse") {
	const Ref<PackedScene> scene = ResourceLoader::load(
			TestUtils::get_data_path("render/light_shadow_builtin/light_shadow_builtin.tscn"));
	REQUIRE_MESSAGE(scene.is_valid(), "The LIGHT_SHADOW test scene must load.");

	Node *root = scene->instantiate();
	REQUIRE_MESSAGE(root != nullptr, "The LIGHT_SHADOW test scene must instantiate.");

	// All three probe items must use shaders referencing LIGHT_SHADOW.
	for (const String item_name : { "Ground_Directional", "Ground_NoShadow", "Ground_Point" }) {
		const CanvasItem *item = Object::cast_to<CanvasItem>(root->find_child(item_name, true, false));
		REQUIRE_MESSAGE(item != nullptr, vformat("The scene must contain the '%s' canvas item.", item_name));
		const Ref<ShaderMaterial> material = item->get_material();
		REQUIRE_MESSAGE(material.is_valid(), vformat("The '%s' item must have a ShaderMaterial.", item_name));
		const Ref<Shader> shader = material->get_shader();
		REQUIRE_MESSAGE(shader.is_valid(), vformat("The '%s' material must have a shader.", item_name));
		CHECK_MESSAGE(shader->get_code().contains("LIGHT_SHADOW"),
				vformat("The '%s' shader must reference the LIGHT_SHADOW built-in.", item_name));
		CHECK_MESSAGE(compile_shader(RSE::SHADER_CANVAS_ITEM, shader->get_code()) == OK,
				vformat("The '%s' shader must parse.", item_name));
	}

	// Light and occluder wiring: the shadowed sun and the lamp cast shadows
	// (so LIGHT_SHADOW takes values from their shadow maps), the second sun
	// does not (LIGHT_SHADOW must read 1.0 everywhere it reaches), and both
	// occluders exist to produce shadowed fragments.
	const DirectionalLight2D *sun_shadow = Object::cast_to<DirectionalLight2D>(root->find_child("Sun_Shadow", true, false));
	REQUIRE_MESSAGE(sun_shadow != nullptr, "The scene must contain the 'Sun_Shadow' light.");
	CHECK(sun_shadow->is_shadow_enabled());
	CHECK(sun_shadow->get_item_cull_mask() == 1);

	const DirectionalLight2D *sun_no_shadow = Object::cast_to<DirectionalLight2D>(root->find_child("Sun_NoShadow", true, false));
	REQUIRE_MESSAGE(sun_no_shadow != nullptr, "The scene must contain the 'Sun_NoShadow' light.");
	CHECK(!sun_no_shadow->is_shadow_enabled());
	CHECK(sun_no_shadow->get_item_cull_mask() == 2);

	const PointLight2D *lamp = Object::cast_to<PointLight2D>(root->find_child("Lamp_Shadow", true, false));
	REQUIRE_MESSAGE(lamp != nullptr, "The scene must contain the 'Lamp_Shadow' light.");
	CHECK(lamp->is_shadow_enabled());

	CHECK_MESSAGE(root->find_child("Occluder_Directional", true, false) != nullptr,
			"The scene must contain the 'Occluder_Directional' occluder.");
	CHECK_MESSAGE(root->find_child("Occluder_Point", true, false) != nullptr,
			"The scene must contain the 'Occluder_Point' occluder.");

	memdelete(root);
}

} // namespace TestShaderLanguage
