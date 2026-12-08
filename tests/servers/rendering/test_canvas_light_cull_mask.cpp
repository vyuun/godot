/**************************************************************************/
/*  test_canvas_light_cull_mask.cpp                                        */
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

// Tests for the DirectionalLight2D range_item_cull_mask support in the GLES3
// (Compatibility) canvas renderer: directional lights are selected per item
// in RasterizerCanvasGLES3::_record_item_commands() through the same
// light_mask & item_mask test used for positional lights, so light() only
// runs for items whose light_mask shares a bit with the light's
// range_item_cull_mask.
//
// The selection itself happens during rendering and needs a GL context, so
// it cannot be exercised headlessly; these tests verify the scene wiring and
// the property plumbing the check depends on. The scene
// tests/data/render/directional_light_cull_mask/directional_light_cull_mask.tscn
// is the on-hardware verification scene (only the item on the matching layer
// must be tinted).

#include "tests/test_macros.h"

TEST_FORCE_LINK(test_canvas_light_cull_mask)

#include "core/io/resource_loader.h"
#include "scene/2d/light_2d.h"
#include "scene/gui/color_rect.h"
#include "scene/main/canvas_item.h"
#include "scene/resources/material.h"
#include "scene/resources/packed_scene.h"
#include "scene/resources/shader.h"

#include "tests/test_utils.h"

TEST_CASE("[CanvasLightCullMask] DirectionalLight2D cull mask test scene wiring") {
	const Ref<PackedScene> scene = ResourceLoader::load(
			TestUtils::get_data_path("render/directional_light_cull_mask/directional_light_cull_mask.tscn"));
	REQUIRE_MESSAGE(scene.is_valid(), "The directional light cull mask test scene must load.");

	Node *root = scene->instantiate();

	const DirectionalLight2D *sun = Object::cast_to<DirectionalLight2D>(root->find_child("Sun_Mask2", true, false));
	REQUIRE_MESSAGE(sun != nullptr, "The scene must contain the 'Sun_Mask2' DirectionalLight2D.");
	CHECK(sun->get_item_cull_mask() == 2);

	const PointLight2D *point = Object::cast_to<PointLight2D>(root->find_child("Point_Mask2", true, false));
	REQUIRE_MESSAGE(point != nullptr, "The scene must contain the 'Point_Mask2' PointLight2D (mixed directional/positional spot-check).");
	CHECK(point->get_item_cull_mask() == 2);

	const ColorRect *lit = Object::cast_to<ColorRect>(root->find_child("Lit_Mask2", true, false));
	REQUIRE_MESSAGE(lit != nullptr, "The scene must contain the 'Lit_Mask2' item.");
	CHECK(lit->get_light_mask() == 2);

	const ColorRect *unlit = Object::cast_to<ColorRect>(root->find_child("Unlit_Mask1", true, false));
	REQUIRE_MESSAGE(unlit != nullptr, "The scene must contain the 'Unlit_Mask1' item.");
	CHECK(unlit->get_light_mask() == 1);

	// Both items must run a light() function so the light pass is observable
	// on hardware: with the cull mask support, light() may only run for
	// 'Lit_Mask2' (both lights) and never for 'Unlit_Mask1'.
	for (const ColorRect *item : { lit, unlit }) {
		Ref<ShaderMaterial> material = item->get_material();
		REQUIRE_MESSAGE(material.is_valid(), vformat("The item '%s' must have a ShaderMaterial.", item->get_name()));
		const Ref<Shader> shader = material->get_shader();
		REQUIRE_MESSAGE(shader.is_valid(), vformat("The item '%s' must have a shader.", item->get_name()));
		CHECK_MESSAGE(shader->get_code().contains("void light()"), vformat("The shader of '%s' must define a light() function.", item->get_name()));
	}

	memdelete(root);
}

TEST_CASE("[CanvasLightCullMask] item cull mask and light mask round-trip") {
	DirectionalLight2D *sun = memnew(DirectionalLight2D);
	// The default mask (layer 1) matches the CanvasItem default light_mask,
	// so a default DirectionalLight2D keeps lighting default items.
	CHECK(sun->get_item_cull_mask() == 1);

	sun->set_item_cull_mask(0b10);
	CHECK(sun->get_item_cull_mask() == 0b10);

	// The 2D render layer mask spans 20 bits.
	sun->set_item_cull_mask(0xFFFFF);
	CHECK(sun->get_item_cull_mask() == 0xFFFFF);

	memdelete(sun);

	PointLight2D *point = memnew(PointLight2D);
	point->set_item_cull_mask(0b110);
	CHECK(point->get_item_cull_mask() == 0b110);
	memdelete(point);

	ColorRect *item = memnew(ColorRect);
	CHECK(item->get_light_mask() == 1);

	item->set_light_mask(0b10);
	CHECK(item->get_light_mask() == 0b10);

	item->set_light_mask(0xFFFFF);
	CHECK(item->get_light_mask() == 0xFFFFF);

	memdelete(item);
}
