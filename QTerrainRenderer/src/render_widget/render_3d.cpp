/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */
#include "qtr/profiling.hpp"
#include "qtr/windows_patch.hpp"

#include <algorithm>
#include <stdexcept>

#include <QOpenGLFunctions>
#include <QVector2D>

#include <backends/imgui_impl_opengl3.h>
#include <imgui.h>

#include "qtr/config.hpp"
#include "qtr/imgui_widgets.hpp"
#include "qtr/logger.hpp"
#include "qtr/mesh.hpp"
#include "qtr/primitives.hpp"
#include "qtr/render_widget.hpp"
#include "qtr/utils.hpp"

namespace qtr
{

void RenderWidget::render_scene_render_3d()
{
  QTR_PROFILE_ZONE("QTR::render_scene_render_3d");
  if (QOpenGLContext::currentContext() != this->context())
    this->makeCurrent();

  // model
  bool flip_x = qtr::Config::get_config()->viewer3d.flip_x;
  bool flip_y = qtr::Config::get_config()->viewer3d.flip_y;

  float cx = flip_x ? -1.f : 1.f;
  float cy = flip_y ? -1.f : 1.f;

  glm::mat4 model = glm::mat4(1.0f);
  model = glm::scale(model, glm::vec3(cx, this->scale_h, cy));

  // shadow map
  glm::mat4 light_space_matrix;
  this->render_shadow_map(model, light_space_matrix);

  // projection - guard against zero height
  int h = this->height();
  int w = this->width();
  if (h <= 0 || w <= 0)
    return;

  float aspect_ratio = static_cast<float>(w) / static_cast<float>(h);

  glm::mat4 projection = this->camera.get_projection_matrix_perspective(aspect_ratio);

  // depth map
  this->render_depth_map(model, this->camera.get_view_matrix(), projection);

  // --- main lit pass

  this->setup_gl_state();

  QOpenGLShaderProgram *p_shader = this->sp_shader_manager->get("shadow_map_lit_pass")
                                       ->get();

  if (p_shader)
  {
    p_shader->bind();

    this->set_common_uniforms(*p_shader,
                              model,
                              projection,
                              this->camera.get_view_matrix(),
                              light_space_matrix);

    // base plane (not in the void: nothing there is lit)
    auto *plane_drawable = this->sp_mesh_manager->get_drawable(keys::mesh::plane);
    if (plane_drawable && plane_drawable->render_params.visible &&
        !this->void_background())
    {
      p_shader->setUniformValue("base_color",
                                toQVec(plane_drawable->render_params.base_color));
      p_shader->setUniformValue("add_ambiant_occlusion", false);
      plane_drawable->draw(p_shader);
    }

    // points
    auto *points_drawable = this->sp_mesh_manager->get_drawable(keys::mesh::points);
    if (points_drawable && points_drawable->render_params.visible)
    {
      p_shader->setUniformValue("add_ambiant_occlusion", false);
      points_drawable->draw(p_shader);
    }

    // path
    auto *path_drawable = this->sp_mesh_manager->get_drawable(keys::mesh::path);
    if (path_drawable && path_drawable->render_params.visible)
    {
      p_shader->setUniformValue("base_color",
                                toQVec(path_drawable->render_params.base_color));
      p_shader->setUniformValue("add_ambiant_occlusion", false);
      path_drawable->draw(p_shader);
    }

    // heightmap
    auto *hmap_drawable = this->sp_mesh_manager->get_drawable(keys::mesh::hmap);
    if (hmap_drawable && hmap_drawable->render_params.visible)
    {
      p_shader->setUniformValue("base_color",
                                toQVec(hmap_drawable->render_params.base_color));
      p_shader->setUniformValue(
          "use_texture_albedo",
          true && !this->bypass_texture_albedo &&
              this->sp_texture_manager->get(keys::tex::albedo)->is_active());

      if (this->sp_texture_manager->get(keys::tex::normal)->is_active())
        p_shader->setUniformValue("normal_map_scaling", this->normal_map_scaling);

      p_shader->setUniformValue("add_ambiant_occlusion", this->add_ambiant_occlusion);
      hmap_drawable->draw(p_shader);

      p_shader->setUniformValue("normal_map_scaling", 0.f);
      p_shader->setUniformValue("use_texture_albedo", false);
    }

    auto *rocks_drawable = this->sp_mesh_manager->get_drawable(keys::mesh::rocks);
    if (rocks_drawable && rocks_drawable->render_params.visible)
      rocks_drawable->draw(p_shader);

    auto *leaves_drawable = this->sp_mesh_manager->get_drawable(keys::mesh::leaves);
    if (leaves_drawable && leaves_drawable->render_params.visible)
      leaves_drawable->draw(p_shader);

    auto *trees_drawable = this->sp_mesh_manager->get_drawable(keys::mesh::trees);
    if (trees_drawable && trees_drawable->render_params.visible)
      trees_drawable->draw(p_shader);

    auto *water_drawable = this->sp_mesh_manager->get_drawable(keys::mesh::water);
    if (water_drawable && water_drawable->render_params.visible)
    {
      p_shader->setUniformValue("spec_strength", this->water_spec_strength);

      p_shader->setUniformValue("add_ambiant_occlusion", false);
      p_shader->setUniformValue("use_texture_albedo", false);

      p_shader->setUniformValue("use_water_colors", true);

      p_shader->setUniformValue("color_shallow_water", toQVec(this->color_shallow_water));
      p_shader->setUniformValue("color_deep_water", toQVec(this->color_deep_water));

      p_shader->setUniformValue("water_color_depth", this->water_color_depth);

      p_shader->setUniformValue("add_water_foam", this->add_water_foam);
      p_shader->setUniformValue("foam_color", toQVec(this->foam_color));
      p_shader->setUniformValue("foam_depth", this->foam_depth);

      p_shader->setUniformValue("add_water_waves", this->add_water_waves);
      p_shader->setUniformValue("angle_spread_ratio", this->angle_spread_ratio);
      p_shader->setUniformValue("waves_alpha", this->waves_alpha);
      p_shader->setUniformValue("waves_kw", this->waves_kw);
      p_shader->setUniformValue("waves_amplitude", this->waves_amplitude);
      p_shader->setUniformValue("waves_normal_amplitude", this->waves_normal_amplitude);

      if (this->animate_waves)
        p_shader->setUniformValue("waves_speed", this->waves_speed);
      else
        p_shader->setUniformValue("waves_speed", 0.f);

      // either use the input mesh or use a simple plane surface as a
      // fallback
      if (water_drawable->is_active())
        water_drawable->draw(p_shader);
    }

    this->unbind_textures();

    p_shader->release();
  }

  // --- background: the sky, or the void's grid
  if (this->void_background())
    this->render_void_grid(model, this->camera.get_view_matrix(), projection);
  else
    this->render_skybox(this->camera.get_view_matrix(), projection);
}

bool RenderWidget::void_background() const { return this->background_mode == 1; }

void RenderWidget::render_void_grid(const glm::mat4 &model,
                                    const glm::mat4 &view,
                                    const glm::mat4 &projection)
{
  QTR_PROFILE_ZONE("QTR::render_void_grid");
  auto *grid_drawable = this->sp_mesh_manager->get_drawable(keys::mesh::void_grid);
  if (!grid_drawable)
    return;

  QOpenGLShaderProgram *p_shader = this->sp_shader_manager->get("void_grid")->get();
  if (!p_shader)
    return;

  // transparent lines over the black clear, behind the terrain: tested
  // against depth, never written to it; always filled, even in wireframe
  glDepthMask(GL_FALSE);
  glEnable(GL_BLEND);
  // The grid fades into the opaque scene, not through the widget.
  glBlendFuncSeparate(GL_SRC_ALPHA,
                      GL_ONE_MINUS_SRC_ALPHA,
                      GL_ONE,
                      GL_ONE_MINUS_SRC_ALPHA);
  glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

  p_shader->bind();
  p_shader->setUniformValue("model", toQMat(model));
  p_shader->setUniformValue("view", toQMat(view));
  p_shader->setUniformValue("projection", toQMat(projection));
  p_shader->setUniformValue("terrain_half",
                            QVector2D(0.5f * this->hmap_wx, 0.5f * this->hmap_wy));
  p_shader->setUniformValue("cell", 0.125f * std::max(this->hmap_wx, this->hmap_wy));
  p_shader->setUniformValue("camera_pos", toQVec(this->camera.position));

  grid_drawable->draw(p_shader);

  p_shader->release();

  glDepthMask(GL_TRUE);
  glPolygonMode(GL_FRONT_AND_BACK, this->wireframe_mode ? GL_LINE : GL_FILL);
}

void RenderWidget::render_skybox(const glm::mat4 &view, const glm::mat4 &projection)
{
  QTR_PROFILE_ZONE("QTR::render_skybox");
  if (!this->show_skybox)
    return;

  auto *skybox_drawable = this->sp_mesh_manager->get_drawable(keys::mesh::skybox);
  if (!skybox_drawable)
    return;

  QOpenGLShaderProgram *p_shader = this->sp_shader_manager->get("skybox")->get();
  if (!p_shader)
    return;

  glDepthFunc(GL_LEQUAL);
  glDepthMask(GL_FALSE);
  glDisable(GL_CULL_FACE);

  p_shader->bind();

  p_shader->setUniformValue("view", toQMat(view));
  p_shader->setUniformValue("projection", toQMat(projection));
  p_shader->setUniformValue("skybox_mode", static_cast<int>(this->skybox_mode));
  p_shader->setUniformValue("skybox_color", toQVec(this->skybox_color));
  p_shader->setUniformValue("skybox_rotation", this->skybox_rotation);
  p_shader->setUniformValue("gamma_correction", this->gamma_correction);
  p_shader->setUniformValue("apply_tonemap", this->apply_tonemap);

  // Fog
  p_shader->setUniformValue("add_fog", this->add_fog);
  p_shader->setUniformValue("fog_color", toQVec(this->fog_color));
  p_shader->setUniformValue("fog_density", this->fog_density);
  p_shader->setUniformValue("fog_height", this->fog_height);
  p_shader->setUniformValue("fog_match_skybox", this->fog_match_skybox);

  bool has_tex = this->sp_texture_manager->get(keys::tex::skybox) &&
                 this->sp_texture_manager->get(keys::tex::skybox)->is_active();
  p_shader->setUniformValue("has_skybox_texture", has_tex);

  if (has_tex)
  {
    this->sp_texture_manager->get(keys::tex::skybox)->bind(0);
    p_shader->setUniformValue("texture_skybox", 0);
  }

  skybox_drawable->draw(p_shader);

  if (has_tex)
    this->sp_texture_manager->get(keys::tex::skybox)->unbind();

  p_shader->release();

  glDepthMask(GL_TRUE);
  glDepthFunc(GL_LESS);
}

void RenderWidget::render_ui_render_3d()
{
  QTR_PROFILE_ZONE("QTR::render_ui_render_3d");
  // must precede any ImGui call: destroying another RenderWidget leaves the
  // global current context null (its destructor destroys the context it
  // selected), and GetIO() dereferences the global
  ImGui::SetCurrentContext(this->imgui_context);

  {
    const float dpr = this->devicePixelRatioF();
    ImGuiIO    &io = ImGui::GetIO();
    io.DisplaySize = ImVec2(float(this->width()), float(this->height()));
    io.DisplayFramebufferScale = ImVec2(dpr, dpr);
  }

  ImGui_ImplOpenGL3_NewFrame();
  ImGui::NewFrame();

  // --- Overlay: FPS ---
  bool changed = false;

  // no in-viewport "Viewer Type" menu bar: the host application switches the
  // render type (set_render_type), e.g. from its own title bar

  // the settings window can be hidden by a host with its own settings UI
  // (set_settings_window_visible); the gizmo and overlays below stay
  if (this->show_settings_window)
  {
    ImGui::SetNextWindowBgAlpha(0.95f);
    ImGui::Begin("Render settings");

    // --- View & Camera ---
    ImGui::SeparatorText("View");
    changed |= ImGui::Checkbox("Orientation gizmo", &this->show_orientation_gizmo);
    changed |= ImGui::Checkbox("Normal visualization", &this->normal_visualization);
    ImGui::SameLine();
    changed |= ImGui::Checkbox("Wireframe", &this->wireframe_mode);
    changed |= ImGui::SliderFloat("Height scale", &this->scale_h, 0.f, 2.f);
    changed |= ImGui::SliderAngle("FOV", &this->camera.fov, 10.f, 180.f);
    changed |= ImGui::Checkbox("Keyboard controls", &this->keyboard_navigation_enabled);
    if (this->keyboard_navigation_enabled)
    {
      ImGui::Indent();
      const char *layout_names[] = {"WASD (QWERTY)", "ZQSD (AZERTY)"};
      int         current_layout = static_cast<int>(this->keyboard_layout);
      if (ImGui::Combo("Layout",
                       &current_layout,
                       layout_names,
                       IM_ARRAYSIZE(layout_names)))
      {
        this->keyboard_layout = static_cast<KeyboardLayout>(current_layout);
        changed = true;
      }

      changed |= ImGui::SliderFloat("Speed", &this->camera_move_speed, 0.1f, 10.f);
      ImGui::Unindent();
    }

    if (ImGui::Button("Reset Camera"))
    {
      this->reset_camera_position();
      this->need_update = true;
    }

    // --- Rendering Toggles ---
    ImGui::SeparatorText("Render Options");

    if (ImGui::BeginTable("#CheckGrid", 2))
    {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      changed |= ImGui::Checkbox(
          "Plane",
          &this->sp_mesh_manager->get_render_params(keys::mesh::plane)->visible);
      //
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      changed |= ImGui::Checkbox(
          "Terrain",
          &this->sp_mesh_manager->get_render_params(keys::mesh::hmap)->visible);
      ImGui::TableNextColumn();
      changed |= ImGui::Checkbox(
          "Water##render",
          &this->sp_mesh_manager->get_render_params(keys::mesh::water)->visible);
      //
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      changed |= ImGui::Checkbox(
          "Points",
          &this->sp_mesh_manager->get_render_params(keys::mesh::points)->visible);
      ImGui::SameLine();
      ImGui::TableNextColumn();
      changed |= ImGui::Checkbox(
          "Path",
          &this->sp_mesh_manager->get_render_params(keys::mesh::path)->visible);
      //
      // ImGui::TableNextRow();
      // ImGui::TableNextColumn();
      // changed |= ImGui::Checkbox("Rocks",
      // &this->sp_mesh_manager->get_render_params(RenderWidget::MESH_ROCKS)->visible);
      // ImGui::TableNextColumn();
      // changed |= ImGui::Checkbox("Trees",
      // &this->sp_mesh_manager->get_render_params(RenderWidget::MESH_TREES)->visible);

      ImGui::EndTable();
    }

    // --- Materials ---
    if (ImGui::CollapsingHeader("Materials", ImGuiTreeNodeFlags_DefaultOpen))
    {
      ImGui::Text("Albedo");
      changed |= ImGui::SliderFloat("Gamma", &this->gamma_correction, 0.01f, 4.f);
      changed |= ImGui::Checkbox("Bypass albedo", &this->bypass_texture_albedo);
      changed |= ImGui::Checkbox("Tonemap", &this->apply_tonemap);

      ImGui::Text("Normal Map");
      changed |= ImGui::SliderFloat("Scaling", &this->normal_map_scaling, 0.f, 2.f);
    }

    // --- Lighting ---
    if (ImGui::CollapsingHeader("Lighting", ImGuiTreeNodeFlags_DefaultOpen))
    {
      changed |= ImGui::SliderAngle("Azimuth", &this->light_phi, -180.f, 180.f);
      changed |= ImGui::SliderAngle("Zenith", &this->light_theta, 0.f, 90.f);
      changed |= ImGui::Checkbox("Sun color from elevation",
                                 &this->sun_light_from_elevation);
      changed |= ImGui::Checkbox("Auto rotate", &this->auto_rotate_light);

      ImGui::Text("Shadow Map");
      changed |= ImGui::Checkbox("Bypass", &this->bypass_shadow_map);
      changed |= ImGui::SliderFloat("Strength", &this->shadow_strength, 0.f, 1.f);

      if (ImGui::TreeNode("Ambient Occlusion"))
      {
        changed |= ImGui::Checkbox("Enable AO", &this->add_ambiant_occlusion);
        changed |= ImGui::SliderFloat("Strength",
                                      &this->ambiant_occlusion_strength,
                                      0.f,
                                      1.f);
        changed |= ImGui::SliderFloat("Radius",
                                      &this->ambiant_occlusion_radius,
                                      0.f,
                                      0.5f);
        ImGui::TreePop();
      }
    }

    // --- Water ---
    if (ImGui::CollapsingHeader("Water", ImGuiTreeNodeFlags_DefaultOpen))
    {
      changed |= ImGui::SliderFloat("Color depth", &this->water_color_depth, 0.f, 0.2f);
      changed |= ImGui::SliderFloat("Specularity", &this->water_spec_strength, 0.f, 1.f);
      changed |= imgui_show_water_preset_selector(this->color_shallow_water,
                                                  this->color_deep_water);

      ImGui::Separator();

      changed |= ImGui::Checkbox("Foam", &this->add_water_foam);
      if (this->add_water_foam)
        changed |= ImGui::SliderFloat("Foam depth", &this->foam_depth, 0.f, 0.1f);

      changed |= ImGui::Checkbox("Waves", &this->add_water_waves);
      if (this->add_water_waves)
      {
        changed |= ImGui::SliderFloat("Wavenumber", &this->waves_kw, 0.f, 2048.f);
        changed |= ImGui::SliderFloat("Amplitude", &this->waves_amplitude, 0.f, 0.1f);
        changed |= ImGui::SliderFloat("Normal amplitude",
                                      &this->waves_normal_amplitude,
                                      0.f,
                                      0.1f);
        changed |= ImGui::SliderAngle("Angle", &this->waves_alpha, -180.f, 180.f);
        changed |= ImGui::SliderFloat("Angle spread",
                                      &this->angle_spread_ratio,
                                      0.f,
                                      0.1f);
        changed |= ImGui::Checkbox("Animate", &this->animate_waves);
        if (this->animate_waves)
          changed |= ImGui::SliderFloat("Speed", &this->waves_speed, 0.f, 1.f);
      }
    }

    // --- Skybox ---
    if (ImGui::CollapsingHeader("Skybox", ImGuiTreeNodeFlags_DefaultOpen))
    {
      changed |= ImGui::Checkbox("Enable skybox", &this->show_skybox);
      if (this->show_skybox)
      {
        const char *skybox_modes[] = {"Uniform Color", "Image (Equirectangular)"};
        int         current_mode = static_cast<int>(this->skybox_mode);
        if (ImGui::Combo("Mode##skybox",
                         &current_mode,
                         skybox_modes,
                         IM_ARRAYSIZE(skybox_modes)))
        {
          this->skybox_mode = static_cast<SkyboxMode>(current_mode);
          changed = true;
        }

        if (this->skybox_mode == SkyboxMode::SKYBOX_UNIFORM_COLOR)
        {
          changed |= ImGui::ColorEdit3("Sky color", glm::value_ptr(this->skybox_color));
        }
        else if (this->skybox_mode == SkyboxMode::SKYBOX_IMAGE)
        {
          changed |= ImGui::SliderAngle("Rotation##skybox",
                                        &this->skybox_rotation,
                                        -180.f,
                                        180.f);
          bool has_tex = this->sp_texture_manager->get(keys::tex::skybox) &&
                         this->sp_texture_manager->get(keys::tex::skybox)->is_active();
          if (!has_tex)
            ImGui::TextColored(ImVec4(1.f, 0.5f, 0.2f, 1.f),
                               "No skybox texture loaded (fallback to sky color)");
        }
      }
    }

    // --- Atmosphere ---
    if (ImGui::CollapsingHeader("Atmosphere", ImGuiTreeNodeFlags_DefaultOpen))
    {
      changed |= ImGui::Checkbox("Fog", &this->add_fog);
      if (this->add_fog)
      {
        changed |= ImGui::SliderFloat("Density##fog", &this->fog_density, 0.f, 100.f);
        changed |= ImGui::SliderFloat("Height##fog", &this->fog_height, 0.f, 1.f);
        changed |= ImGui::Checkbox("Match skybox horizon", &this->fog_match_skybox);
        if (!this->fog_match_skybox)
          changed |= ImGui::ColorEdit3("Color##fog", glm::value_ptr(this->fog_color));
      }

      changed |= ImGui::Checkbox("Scattering", &this->add_atmospheric_scattering);
      if (this->add_atmospheric_scattering)
      {
        changed |= ImGui::SliderFloat("Density##scat",
                                      &this->scattering_density,
                                      0.f,
                                      1.f);
        changed |= ImGui::SliderFloat("Fog strength##scat",
                                      &this->fog_strength,
                                      0.f,
                                      1.f);
        changed |= ImGui::SliderFloat("Scattering ratio##scat",
                                      &this->fog_scattering_ratio,
                                      0.f,
                                      1.f);
        changed |= ImGui::ColorEdit3("Rayleigh color",
                                     glm::value_ptr(this->rayleigh_color));
        changed |= ImGui::ColorEdit3("Mie color", glm::value_ptr(this->mie_color));
      }
    }

    ImGui::End(); // "Render settings"
  } // show_settings_window

  // --- Orientation gizmo ---
  if (this->show_orientation_gizmo)
  {
    ImGuiViewport *viewport = ImGui::GetMainViewport();
    const float    gizmo_radius = 45.0f;
    const ImVec2   gizmo_center(viewport->WorkPos.x + viewport->WorkSize.x - 65.0f -
                                  this->overlay_inset_right,
                              viewport->WorkPos.y + 65.0f + this->overlay_inset_top);

    changed |= imgui_orientation_gizmo(this->alpha_x,
                                       this->alpha_y,
                                       gizmo_center,
                                       gizmo_radius,
                                       this->gizmo_font);
  }

  // --- Mouse controls overlay ---
  if (QTR_CONFIG->viewer3d.show_mouse_control)
  {
    // Offset from top-right corner
    const ImVec2 padding(20.0f, 20.0f);

    // Get main viewport
    ImGuiViewport *viewport = ImGui::GetMainViewport();

    // Position at top-right (offset below gizmo if both are shown)
    float  y_offset = (this->show_orientation_gizmo) ? 130.0f : padding.y;
    ImVec2 pos = ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - padding.x -
                            this->overlay_inset_right,
                        viewport->WorkPos.y + y_offset + this->overlay_inset_top);

    // Window flags for overlay
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                             ImGuiWindowFlags_NoBackground |
                             ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;

    // Remove frame/border
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));

    // Set exact screen position
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.35f);

    if (ImGui::Begin("MouseControlsOverlay", nullptr, flags))
    {
      ImGui::Text("LMB: Rotate");
      ImGui::Text("Wheel: Zoom");
      ImGui::Text("RMB: Pan");
      if (this->keyboard_navigation_enabled)
      {
        if (this->keyboard_layout == KeyboardLayout::WASD)
          ImGui::Text("WASD: Move (E/Q: Up/Down)");
        else
          ImGui::Text("ZQSD: Move (E/A: Up/Down)");
      }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
  }

  this->need_update |= changed;

  // --- IO / camera control ---
  ImGuiIO &io = this->get_imgui_io();

  if (!io.WantCaptureMouse) // only outside the ImGUI window
  {
    // Check if click/drag is within gizmo to prevent duplicate camera movement
    bool inside_gizmo = false;
    if (this->show_orientation_gizmo)
    {
      ImGuiViewport *viewport = ImGui::GetMainViewport();
      ImVec2         gizmo_center(viewport->WorkPos.x + viewport->WorkSize.x - 65.0f -
                              this->overlay_inset_right,
                          viewport->WorkPos.y + 65.0f + this->overlay_inset_top);
      float          dx = io.MousePos.x - gizmo_center.x;
      float          dy = io.MousePos.y - gizmo_center.y;
      if (dx * dx + dy * dy <= (45.0f * 1.25f) * (45.0f * 1.25f))
        inside_gizmo = true;
    }

    if (!inside_gizmo)
    {
      if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
      {
        this->alpha_y -= io.MouseDelta.x * 0.005f;
        this->alpha_x += io.MouseDelta.y * 0.005f;
        this->alpha_x = glm::clamp(this->alpha_x,
                                   -0.99f * glm::half_pi<float>(),
                                   0.99f * glm::half_pi<float>());
      }

      if (ImGui::IsMouseDown(ImGuiMouseButton_Right))
      {
        glm::vec3 right_h(cos(this->alpha_y), 0.f, -sin(this->alpha_y));
        float     factor = 0.001f * this->distance;
        this->target -= right_h * (io.MouseDelta.x * factor);
        this->target.y += io.MouseDelta.y * factor;
      }

      if (io.MouseWheel != 0.0f)
      {
        const float new_distance = glm::clamp(this->distance *
                                                  (1.0f - io.MouseWheel * 0.1f),
                                              0.f,
                                              50.0f);

        // zoom towards the pointer: the point under it, on the plane through
        // the target facing the camera, stays under it
        const float w = static_cast<float>(this->width());
        const float h = static_cast<float>(this->height());
        if (this->distance > 0.f && w > 0.f && h > 0.f)
        {
          const glm::mat4 inv = glm::inverse(
              this->camera.get_projection_matrix_perspective(w / h) *
              this->camera.get_view_matrix());
          const glm::vec4 end = inv * glm::vec4(2.f * io.MousePos.x / w - 1.f,
                                                1.f - 2.f * io.MousePos.y / h,
                                                1.f,
                                                1.f);
          const glm::vec3 ray = glm::vec3(end) / end.w - this->camera.position;
          const glm::vec3 forward = this->camera.target - this->camera.position;
          const float     t = glm::dot(forward, forward) / glm::dot(ray, forward);
          const glm::vec3 p = this->camera.position + t * ray;
          this->target = p + (this->target - p) * (new_distance / this->distance);
        }
        this->distance = new_distance;
      }
    }
  }
  else
  {
    // to force frame update for ImGUI submenus...
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) ||
        ImGui::IsMouseReleased(ImGuiMouseButton_Right))
      this->need_update = true;
  }

  // --- Render ---
  ImGui::Render();
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

} // namespace qtr
