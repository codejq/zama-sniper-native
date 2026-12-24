// ZamaGame: close combat (knife, grenades), explosions, enemy rockets, airstrikes,
// the score (combo, medals, killstreak rewards), weather, and how a mission ends.
#include "game.h"

#include "actors.h"
#include "audio.h"
#include "materials.h"
#include "player.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/cpu_particles3d.hpp>
#include <godot_cpp/classes/gradient.hpp>
#include <godot_cpp/classes/gradient_texture2d.hpp>
#include <godot_cpp/classes/physics_direct_space_state3d.hpp>
#include <godot_cpp/classes/physics_ray_query_parameters3d.hpp>
#include <godot_cpp/classes/quad_mesh.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/world3d.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace zama {

void ZamaGame::apply_loadout() {
	Profile &pr = Profile::get();
	Player::Loadout l;
	l.max_health = MAX_HEALTH + 30.0f * pr.upgrades[UP_HEALTH];
	l.start_armor = 35.0f * pr.upgrades[UP_ARMOR];
	l.damage = 1.0f + 0.12f * pr.upgrades[UP_DAMAGE];
	l.reload = std::pow(0.82f, float(pr.upgrades[UP_RELOAD]));
	l.extra_mag = 3 * pr.upgrades[UP_MAG];
	l.zoom_levels = 2 + pr.upgrades[UP_ZOOM];
	l.grenades = 3 + pr.upgrades[UP_GRENADES];
	l.medkits = START_MEDKITS + pr.upgrades[UP_MEDKITS];
	player_->apply_loadout(l);
}

// Rain, snow, dust, falling leaves or ash: CPU particles around the sniper (cheap on
// every renderer), thinned out by the quality preset.
void ZamaGame::setup_weather() {
	const WorldStyle &s = Levels::style();
	if (s.weather == Weather::None || q_->weather <= 0.0f || !player_) return;
	CPUParticles3D *p = memnew(CPUParticles3D);
	p->set_name("Weather");
	Ref<QuadMesh> quad;
	quad.instantiate();
	Ref<StandardMaterial3D> mat;
	mat.instantiate();
	mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
	mat->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
	mat->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
	mat->set_billboard_mode(BaseMaterial3D::BILLBOARD_PARTICLES);
	mat->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
	int amount = 400;
	float life = 4.0f;
	Vector3 gravity(0, -2, 0), dir(0, -1, 0);
	float vmin = 0, vmax = 0, spread = 10;
	Color col(1, 1, 1, 0.8f);
	Vector2 size(0.06f, 0.06f);
	switch (s.weather) {
		case Weather::Rain:
			amount = 1400; life = 1.1f; gravity = Vector3(0.8f, -32, 0.3f); vmin = 6; vmax = 9; spread = 3;
			col = Color(0.72f, 0.78f, 0.88f, 0.32f); size = Vector2(0.018f, 0.55f);
			mat->set_billboard_mode(BaseMaterial3D::BILLBOARD_FIXED_Y);
			break;
		case Weather::Snow:
			amount = 900; life = 6.0f; gravity = Vector3(0.4f, -1.1f, 0.2f); vmin = 0.2f; vmax = 0.8f; spread = 60;
			col = Color(1, 1, 1, 0.9f); size = Vector2(0.06f, 0.06f);
			break;
		case Weather::Dust:
			amount = 420; life = 4.5f; gravity = Vector3(3.5f, -0.1f, 1.0f); dir = Vector3(1, 0.05f, 0.3f); vmin = 4; vmax = 8; spread = 15;
			col = Color(0.85f, 0.72f, 0.5f, 0.22f); size = Vector2(0.5f, 0.5f);
			break;
		case Weather::Leaves:
			amount = 260; life = 7.0f; gravity = Vector3(0.6f, -0.9f, 0.3f); vmin = 0.3f; vmax = 1.2f; spread = 80;
			col = Color(0.92f, 0.45f, 0.12f, 0.95f); size = Vector2(0.11f, 0.08f);
			break;
		case Weather::Ash:
			amount = 600; life = 7.0f; gravity = Vector3(0.3f, -0.5f, 0.1f); vmin = 0.1f; vmax = 0.5f; spread = 80;
			col = Color(0.32f, 0.3f, 0.29f, 0.85f); size = Vector2(0.05f, 0.05f);
			break;
		case Weather::Fireflies:
			amount = 120; life = 6.0f; gravity = Vector3(0, 0.05f, 0); vmin = 0.2f; vmax = 0.5f; spread = 180;
			col = Color(1.0f, 0.9f, 0.4f, 1.0f); size = Vector2(0.05f, 0.05f);
			break;
		default: break;
	}
	if (s.weather == Weather::Fireflies) {
		mat->set_emission(Color(1.0f, 0.85f, 0.3f));
	}
	if (s.weather != Weather::Rain && s.weather != Weather::Leaves) {
		// A soft round dot instead of a hard square: dust puffs, snowflakes and ash
		// read as specks, not little boxes. A 32x32 texture costs nothing.
		Ref<Gradient> g;
		g.instantiate();
		g->set_color(0, Color(1, 1, 1, 1));
		g->set_color(1, Color(1, 1, 1, 0));
		Ref<GradientTexture2D> dot;
		dot.instantiate();
		dot->set_gradient(g);
		dot->set_width(32);
		dot->set_height(32);
		dot->set_fill(GradientTexture2D::FILL_RADIAL);
		dot->set_fill_from(Vector2(0.5f, 0.5f));
		dot->set_fill_to(Vector2(0.5f, 0.0f));
		mat->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, dot);
		if (s.weather == Weather::Dust) size *= 2.4f;   // soft edges make the puff look smaller
		else size *= 1.6f;
	}
	quad->set_size(size);
	quad->set_material(mat);
	p->set_mesh(quad);
	p->set_amount(std::max(30, int(amount * q_->weather)));
	p->set_lifetime(life);
	p->set_pre_process_time(life);
	p->set_use_local_coordinates(false);
	p->set_emission_shape(CPUParticles3D::EMISSION_SHAPE_BOX);
	p->set_emission_box_extents(Vector3(26, 10, 26));
	p->set_position(Vector3(0, 9, 0));
	p->set_direction(dir);
	p->set_spread(spread);
	p->set_gravity(gravity);
	p->set_param_min(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, vmin);
	p->set_param_max(CPUParticles3D::PARAM_INITIAL_LINEAR_VELOCITY, vmax);
	if (s.weather == Weather::Leaves) {
		p->set_param_min(CPUParticles3D::PARAM_ANGULAR_VELOCITY, -180.0f);
		p->set_param_max(CPUParticles3D::PARAM_ANGULAR_VELOCITY, 180.0f);
	}
	p->set_color(col);
	p->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	player_->add_child(p);
}

void ZamaGame::add_score(int points, const Vector3 &where, const Color &color) {
	run_.score = std::max(0, run_.score + points);
	Popup p;
	p.text = points >= 0 ? vformat("+%d", points) : vformat("%d", points);
	p.pos = where;
	p.color = color;
	popups_.push_back(p);
	if (popups_.size() > 16) popups_.erase(popups_.begin());
}

void ZamaGame::medal(const String &text, int points) {
	medal_text_ = points > 0 ? vformat("%s  +%d", text, points) : text;
	medal_timer_ = 2.2f;
	if (points > 0) run_.score += points;
	sound().tone(880.0f, 0.12f, 0.08f, Sound::Wave::Square, 1320.0f);
}

void ZamaGame::on_kill(Robot *r, KillCause cause, bool head, float distance) {
	if (!r || ended_) return;
	run_.kills++;
	if (head) run_.headshots++;
	if (r->is_soldier()) run_.soldiers++;
	else run_.robots++;
	if (r->commander) run_.commanders++;
	if (cause == KILL_MELEE) run_.melee_kills++;
	if (cause == KILL_GRENADE) run_.grenade_kills++;
	if (cause == KILL_VEHICLE) run_.vehicle_kills++;
	if (distance >= 200.0f) run_.long_shots++;
	run_.longest = std::max(run_.longest, distance);

	combo_ = combo_timer_ > 0 ? std::min(5, combo_ + 1) : 1;
	combo_timer_ = 5.0f;
	run_.best_combo = std::max(run_.best_combo, combo_);
	multi_ = multi_timer_ > 0 ? multi_ + 1 : 1;
	multi_timer_ = 2.0f;
	run_.best_multi = std::max(run_.best_multi, multi_);

	int base = r->boss ? 3000 : (r->commander ? 400 : (r->is_soldier() ? 75 : 100));
	int bonus = 0;
	if (head) bonus += 50;
	if (cause == KILL_MELEE) bonus += 100;
	if (cause == KILL_VEHICLE) bonus += 40;
	if (distance >= 150.0f) bonus += int(distance * 0.5f);
	bool stealth = r->awareness < 0.35f && cause != KILL_VEHICLE;
	if (stealth) { bonus += 60; run_.stealth_kills++; }
	add_score((base + bonus) * combo_, r->chest() + Vector3(0, 0.6f * r->scale, 0), head ? Color(1.0f, 0.4f, 0.3f) : Color(1.0f, 0.9f, 0.5f));

	if (multi_ == 2) medal("DOUBLE KILL", 150);
	else if (multi_ == 3) medal("TRIPLE KILL", 300);
	else if (multi_ >= 4) medal("RAMPAGE", 500);
	else if (r->boss) medal("WARLORD DOWN", 0);
	else if (r->commander) medal("COMMANDER ELIMINATED", 0);
	else if (distance >= 250.0f) medal(vformat("LONG SHOT %d m", int(distance)), 0);
	else if (cause == KILL_MELEE) medal(stealth ? "SILENT TAKEDOWN" : "KNIFE KILL", 0);
	else if (cause == KILL_VEHICLE && distance < 1.0f) medal("ROADKILL", 0);
	else if (combo_ >= 3) medal(vformat("COMBO x%d", combo_), 0);
	hit_marker_ = 0.3f;
	hit_marker_kill_ = true;
	streak_++;
	if (streak_ % 6 == 0) killstreak_reward();
}

void ZamaGame::on_tank_kill(KillCause cause, float distance) {
	if (ended_) return;
	run_.tanks++;
	combo_ = combo_timer_ > 0 ? std::min(5, combo_ + 1) : 1;
	combo_timer_ = 5.0f;
	run_.best_combo = std::max(run_.best_combo, combo_);
	if (cause == KILL_VEHICLE) run_.vehicle_kills++;
	if (cause == KILL_GRENADE) run_.grenade_kills++;
	add_score(500 * combo_, player_->get_global_position() + Vector3(0, 2, 0), Color(1.0f, 0.6f, 0.2f));
	medal("TANK DESTROYED", 0);
	streak_ += 2;
	if (streak_ % 6 <= 1 && streak_ >= 6) killstreak_reward();
	(void)distance;
}

void ZamaGame::on_civilian_hit(Civilian *c, const String &how) {
	run_.civilians_hurt++;
	civilians_hit_++;
	combo_ = 1;
	combo_timer_ = 0;
	add_score(-250, c->get_global_position() + Vector3(0, 1.8f, 0), Color(1.0f, 0.3f, 0.25f));
	// Killing an innocent costs half the sniper's power: health and armour.
	player_->lose_power(0.5f);
	if (c->is_dog()) sound().bark(c->get_global_position());
	else sound().scream(c->get_global_position());
	show_message(how + U(" You lost half your power"), 3.5f);
}

void ZamaGame::killstreak_reward() {
	int kind = rewards_ % 3;
	rewards_++;
	if (kind == 0) {
		recon_time_ = 25.0f;
		medal("KILLSTREAK: RECON DRONE", 0);
		show_message("Recon drone up: every enemy within 200 m is marked for 25 s", 3.0f);
	} else if (kind == 1) {
		// The densest group of enemies (not too close to the sniper) gets five shells.
		Robot *best = nullptr;
		int best_n = 0;
		Vector3 me = player_->get_global_position();
		for (Robot *r : ai_.robots()) {
			if (!r->alive() || r->boss) continue;
			float d = flat_dist(r->get_global_position(), me);
			if (d < 25.0f || d > 300.0f) continue;
			int n = 0;
			for (Robot *o : ai_.robots()) n += (o->alive() && flat_dist(o->get_global_position(), r->get_global_position()) < 18.0f) ? 1 : 0;
			if (n > best_n) { best_n = n; best = r; }
		}
		if (best) {
			Vector3 t = best->get_global_position();
			Rng rng(uint64_t(run_time_ * 977.0f) + 11);
			for (int i = 0; i < 5; i++) {
				Vector3 to = world_->ground(t.x + rng.range(-9.0f, 9.0f), t.z + rng.range(-9.0f, 9.0f));
				Projectile p;
				p.rocket = true;
				p.friendly = true;
				p.from = to + Vector3(40.0f, 160.0f, 20.0f);
				p.to = to;
				p.flight = 1.6f + i * 0.3f;
				p.pos = p.from;
				Ref<BoxMesh> m;
				m.instantiate();
				m->set_size(Vector3(0.3f, 0.3f, 1.6f));
				p.mesh = memnew(MeshInstance3D);
				p.mesh->set_mesh(m);
				p.mesh->set_material_override(Materials::glow(Color(1.0f, 0.7f, 0.3f), 4.0f));
				add_child(p.mesh);
				p.mesh->set_global_position(p.from);
				projectiles_.push_back(p);
			}
			medal("KILLSTREAK: AIRSTRIKE", 0);
			show_message("Airstrike inbound on the largest enemy group", 3.0f);
		} else {
			recon_time_ = 25.0f;
			medal("KILLSTREAK: RECON DRONE", 0);
		}
	} else {
		player_->refill_ammo();
		player_->heal_full();
		player_->fill_armor();
		player_->add_grenades(2);
		player_->add_medkits(1);
		medal("KILLSTREAK: SUPPLY DROP", 0);
		show_message("Supply drop: full health, armour, ammo, +2 grenades, +1 medkit", 3.0f);
	}
}

void ZamaGame::melee_attack(const Vector3 &pos, const Vector3 &fwd) {
	Robot *target = nullptr;
	float best = 1e9f;
	for (Robot *r : ai_.robots()) {
		if (!r->alive()) continue;
		Vector3 d = r->get_global_position() - pos;
		d.y = 0;
		float dist = d.length() - r->body_radius();
		if (dist > 3.0f || std::abs(r->get_global_position().y - pos.y) > 2.5f * r->scale) continue;
		float facing = d.length() > 0.01f ? d.normalized().dot(fwd) : 1.0f;
		if (facing < 0.25f) continue;   // within about 75 degrees either side
		float score = dist + (1.0f - facing) * 1.5f;   // nearest, then most in front
		if (score < best) { best = score; target = r; }
	}
	if (!target) {
		sound().knife_swing();
		return;
	}
	bool unaware = target->awareness < 0.35f;
	float damage = target->boss ? 90.0f : (target->is_soldier() || target->commander ? (unaware ? 1000.0f : 160.0f) : (unaware ? 1000.0f : 120.0f));
	fx_.spark(target->chest(), target->is_soldier());
	sound().knife_swing();
	sound().knife_hit(!target->is_soldier());
	bool killed = target->take_hit(1.0f * target->scale, damage);
	ai_.on_robot_hit(target, player_->eye_position(), killed);
	if (killed) {
		if (target->is_soldier()) sound().soldier_down(target->chest());
		else sound().robot_down(target->chest());
		target->drop_gun();
		on_kill(target, KILL_MELEE, false, 0.0f);
	} else {
		hit_marker_ = 0.2f;
		hit_marker_kill_ = false;
	}
}

void ZamaGame::throw_grenade(const Vector3 &from, const Vector3 &vel) {
	Projectile p;
	p.pos = from;
	p.vel = vel;
	p.fuse = 2.2f;
	p.friendly = true;
	Ref<SphereMesh> m;
	m.instantiate();
	m->set_radius(0.07f);
	m->set_height(0.14f);
	m->set_radial_segments(8);
	m->set_rings(4);
	p.mesh = memnew(MeshInstance3D);
	p.mesh->set_mesh(m);
	p.mesh->set_material_override(Materials::solid(Color(0.2f, 0.24f, 0.14f), 0.7f));
	add_child(p.mesh);
	p.mesh->set_global_position(from);
	projectiles_.push_back(p);
	sound().grenade_throw();
}

void ZamaGame::enemy_rocket(const Vector3 &from, const Vector3 &to) {
	Projectile p;
	p.rocket = true;
	p.friendly = false;
	p.from = from;
	p.to = to;
	p.pos = from;
	p.flight = std::max(0.6f, from.distance_to(to) / 38.0f);
	Ref<BoxMesh> m;
	m.instantiate();
	m->set_size(Vector3(0.25f, 0.25f, 1.1f));
	p.mesh = memnew(MeshInstance3D);
	p.mesh->set_mesh(m);
	p.mesh->set_material_override(Materials::glow(Color(1.0f, 0.35f, 0.15f), 4.0f));
	add_child(p.mesh);
	p.mesh->set_global_position(from);
	projectiles_.push_back(p);
	sound().rocket_launch(from);
}

void ZamaGame::player_missile(const Vector3 &from, const Vector3 &dir) {
	Projectile p;
	p.missile = true;
	p.friendly = true;
	p.pos = from;
	p.vel = dir.normalized() * 75.0f;
	p.fuse = 6.0f;
	// A white body with a burning tail, so it can be followed in flight.
	p.mesh = memnew(MeshInstance3D);
	Ref<BoxMesh> body;
	body.instantiate();
	body->set_size(Vector3(0.14f, 0.14f, 0.9f));
	p.mesh->set_mesh(body);
	p.mesh->set_material_override(Materials::solid(Color(0.9f, 0.9f, 0.88f), 0.5f));
	Ref<SphereMesh> flame;
	flame.instantiate();
	flame->set_radius(0.12f);
	flame->set_height(0.24f);
	flame->set_radial_segments(8);
	flame->set_rings(4);
	MeshInstance3D *tail = memnew(MeshInstance3D);
	tail->set_mesh(flame);
	tail->set_material_override(Materials::glow(Color(1.0f, 0.55f, 0.15f), 6.0f));
	tail->set_position(Vector3(0, 0, 0.5f));
	tail->set_scale(Vector3(1, 1, 2.2f));
	p.mesh->add_child(tail);
	add_child(p.mesh);
	p.mesh->look_at_from_position(from, from + dir, std::abs(dir.y) > 0.98f ? Vector3(0, 0, 1) : Vector3(0, 1, 0));
	projectiles_.push_back(p);
	sound().rocket_launch(from);
	ai_.on_player_fired(from, from, dir);
}

bool ZamaGame::bullet_vs_flyers(const Vector3 &a, Vector3 &b, float damage) {
	Vector3 at;
	int i = flyers_.ray_hit(a, b, at);
	if (i < 0 || !player_) return false;
	b = at;
	flyers_.damage(i, damage, *this, *player_);
	hit_marker_ = 0.2f;
	hit_marker_kill_ = false;
	return true;
}

void ZamaGame::step_projectiles(float delta) {
	if (projectiles_.empty()) return;
	PhysicsDirectSpaceState3D *space = get_world_3d()->get_direct_space_state();
	for (size_t i = 0; i < projectiles_.size();) {
		Projectile &p = projectiles_[i];
		p.age += delta;
		bool boom = false;
		if (p.missile) {
			// Straight and fast; it bursts on the first thing in its way (a bird or
			// drone too), or at the end of its fuel.
			Vector3 prev = p.pos;
			Vector3 next = p.pos + p.vel * delta;
			TypedArray<RID> exclude;
			if (player_) exclude.push_back(player_->get_rid());
			Dictionary hit = space->intersect_ray(PhysicsRayQueryParameters3D::create(prev, next, LAYER_WORLD | LAYER_ROBOT | LAYER_CIVILIAN | LAYER_VEHICLE, exclude));
			if (!hit.is_empty()) {
				next = hit["position"];
				boom = true;
			}
			Vector3 at;
			if (flyers_.ray_hit(prev, next, at) >= 0) {
				next = at;
				boom = true;
			}
			p.pos = next;
			p.fuse -= delta;
			if (p.fuse <= 0) boom = true;
			if (p.mesh) p.mesh->set_global_position(p.pos);
		} else if (p.rocket) {
			float k = std::min(1.0f, p.age / p.flight);
			Vector3 prev = p.pos;
			p.pos = p.from.lerp(p.to, k) + Vector3(0, std::sin(k * 3.14159f) * p.from.distance_to(p.to) * 0.06f, 0);
			if (p.mesh && (p.pos - prev).length() > 0.001f) p.mesh->look_at_from_position(p.pos, p.pos + (p.pos - prev), Vector3(0, 1, 0));
			boom = k >= 1.0f;
		} else {
			Vector3 prev = p.pos;
			p.vel.y -= GRAVITY * delta;
			Vector3 next = p.pos + p.vel * delta;
			Dictionary hit = space->intersect_ray(PhysicsRayQueryParameters3D::create(prev, next, LAYER_WORLD | LAYER_VEHICLE));
			if (!hit.is_empty()) {
				Vector3 n = hit["normal"];
				Vector3 at = hit["position"];
				if (p.vel.length() > 1.5f) sound().grenade_bounce(at, p.vel.length() / 12.0f);
				p.vel = (p.vel - n * 2.0f * p.vel.dot(n)) * 0.4f;
				next = at + n * 0.08f;
			}
			float g = world_->ground(next.x, next.z).y + 0.07f;
			if (next.y < g) {
				next.y = g;
				if (std::abs(p.vel.y) > 1.5f) sound().grenade_bounce(next, std::abs(p.vel.y) / 10.0f);
				p.vel.y = std::abs(p.vel.y) * 0.3f;
				p.vel.x *= 0.6f;
				p.vel.z *= 0.6f;
			}
			p.pos = next;
			p.fuse -= delta;
			boom = p.fuse <= 0;
			if (p.mesh) p.mesh->set_global_position(p.pos);
		}
		if (boom) {
			Vector3 at = p.pos;
			bool friendly = p.friendly;
			bool rocket = p.rocket;
			bool missile = p.missile;
			float p_age = p.age;
			if (p.mesh) p.mesh->queue_free();
			projectiles_[i] = projectiles_.back();
			projectiles_.pop_back();
			// Armed after 5 m, so one fired into a wall at his feet is a dud, not a blast.
			if (missile && p_age < 0.07f) { fx_.spark(at, false); sound().impact(0); }
			else if (missile) explosion(at, 8.0f, 320.0f, true, KILL_EXPLOSION);
			else if (rocket) explosion(at, friendly ? 9.0f : 5.5f, friendly ? 260.0f : 55.0f, friendly, KILL_EXPLOSION);
			else explosion(at, 7.0f, 230.0f, true, KILL_GRENADE);
			continue;
		}
		if (p.mesh && p.rocket) p.mesh->set_global_position(p.pos);
		i++;
	}
}

void ZamaGame::explosion(const Vector3 &at, float radius, float damage, bool by_player, KillCause cause) {
	tanks_.explode(at, std::max(0.6f, radius / 5.0f));
	fx_.spark(at, false);
	Vector3 me = player_ ? player_->get_global_position() : at;
	if (by_player) {
		for (Robot *r : ai_.robots()) {
			if (!r->alive()) continue;
			float d = at.distance_to(r->chest()) - r->body_radius();
			if (d > radius) continue;
			float dmg = damage * std::clamp(1.0f - d / radius, 0.25f, 1.0f);
			bool killed = r->take_hit(1.0f * r->scale, dmg);
			ai_.on_robot_hit(r, at, killed);
			if (killed) {
				if (r->is_soldier()) sound().soldier_down(r->chest());
				else sound().robot_down(r->chest());
				r->drop_gun();
				on_kill(r, cause, false, flat_dist(r->get_global_position(), me));
			} else {
				hit_marker_ = 0.2f;
				hit_marker_kill_ = false;
			}
		}
		for (Tank &t : tanks_.list()) {
			if (!t.alive()) continue;
			float d = flat_dist(t.pos, at);
			if (d > radius + 3.0f) continue;
			if (tanks_.damage(t, damage * 0.9f * std::clamp(1.0f - d / (radius + 3.0f), 0.3f, 1.0f), me)) on_tank_kill(cause, flat_dist(t.pos, me));
		}
		mission_.blast(at, radius, damage);
		ai_.on_player_fired(at, at, Vector3(0, 1, 0));
	}
	for (Civilian *c : ai_.civilians()) {
		if (!c->alive() || c->get_global_position().distance_to(at) > radius * 0.8f) continue;
		c->kill();
		if (by_player) on_civilian_hit(c, c->is_dog() ? U("Your blast killed a dog!") : U("Your blast killed a civilian!"));
	}
	if (player_ && !player_->is_dead()) {
		float d = at.distance_to(me + Vector3(0, 0.9f, 0));
		if (d < radius) player_->damage(damage * (1.0f - d / radius) * (by_player ? 0.4f : 1.0f), at);
	}
	if (player_) vehicles_.blast(at, radius, damage * (by_player ? 0.4f : 1.0f), *this, *player_);
	if (player_) flyers_.blast(at, radius, damage, by_player, *this, *player_);
	ai_.scare(at, 40.0f);
}

void ZamaGame::player_hurt(float amount) {
	run_.damage_taken += amount;
}

float ZamaGame::vehicle_absorb(float amount) {
	return player_ ? vehicles_.absorb(amount, *this, *player_) : amount;
}

void ZamaGame::step_combat(float delta) {
	if (combo_timer_ > 0) {
		combo_timer_ -= delta;
		if (combo_timer_ <= 0) combo_ = 1;
	}
	multi_timer_ = std::max(0.0f, multi_timer_ - delta);
	recon_time_ = std::max(0.0f, recon_time_ - delta);
	medal_timer_ = std::max(0.0f, medal_timer_ - delta);
	hit_marker_ = std::max(0.0f, hit_marker_ - delta);
	for (size_t i = 0; i < popups_.size();) {
		popups_[i].age += delta;
		if (popups_[i].age > 1.4f) popups_.erase(popups_.begin() + i);
		else i++;
	}
	if (!ended_) run_.time += delta;
	// Lava: instant death.
	if (player_ && !player_->is_dead() && !player_->god_mode && !player_->driving() && world_->in_lava(player_->get_global_position())) {
		player_->damage(10000.0f, player_->get_global_position());
		show_message("You fell into the lava!", 3.0f);
	}
	mission_.step(delta);
	if (!ended_ && mission_.complete()) end_mission(true, vformat("%s: MISSION COMPLETE", Levels::current().name));
	if (end_timer_ > 0) {
		end_timer_ -= delta;
		if (end_timer_ <= 0) {
			Session::mode = Session::Mode::Menu;
			Session::menu_page = 5;   // results
			reload_with_loading(-1);
		}
	}
}

void ZamaGame::end_mission(bool won, const String &text) {
	if (ended_) return;
	ended_ = true;
	won_ = won;
	const LevelDef &def = Levels::current();
	if (won) {
		int time_bonus = std::max(0, int((def.par_seconds - run_.time) * 4.0f));
		int health_bonus = int(player_->health());
		run_.score += 1000 + time_bonus + health_bonus;
		medal("MISSION COMPLETE", 1000);
		sound().pickup(true);
	}
	Session::last_run = run_;
	Session::last_level = level_index_;
	// Screenshots and benchmarks do not touch the career.
	if (!shot_skip_career_ || (shot_path_.is_empty() && bench_seconds_ <= 0)) {
		Session::last_result = Profile::get().finish_mission(level_index_, run_, won);
		Session::has_result = true;
	}
	if (won) {
		show_message(text, 1e9f);
		end_timer_ = (!shot_skip_career_ || (shot_path_.is_empty() && bench_seconds_ <= 0)) ? (shot_skip_career_ ? 5.0f : 2.0f) : -1.0f;
	} else {
		show_message(text, 1e9f);
	}
}

} // namespace zama
