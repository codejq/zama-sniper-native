#include "mission.h"

#include "actors.h"
#include "ai_director.h"
#include "audio.h"
#include "game.h"
#include "materials.h"
#include "player.h"
#include "tanks.h"
#include "world.h"

#include <godot_cpp/classes/box_mesh.hpp>
#include <godot_cpp/classes/collision_shape3d.hpp>
#include <godot_cpp/classes/cylinder_mesh.hpp>
#include <godot_cpp/classes/cylinder_shape3d.hpp>
#include <godot_cpp/classes/omni_light3d.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace zama {

namespace {

MeshInstance3D *box_mesh(Node3D *parent, const Vector3 &size, const Vector3 &at, const Ref<Material> &mat) {
	Ref<BoxMesh> m;
	m.instantiate();
	m->set_size(size);
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_mesh(m);
	mi->set_material_override(mat);
	mi->set_position(at);
	parent->add_child(mi);
	return mi;
}

MeshInstance3D *cyl_mesh(Node3D *parent, float r_top, float r_bottom, float h, const Vector3 &at, const Ref<Material> &mat, int segs = 12) {
	Ref<CylinderMesh> m;
	m.instantiate();
	m->set_top_radius(r_top);
	m->set_bottom_radius(r_bottom);
	m->set_height(h);
	m->set_radial_segments(segs);
	MeshInstance3D *mi = memnew(MeshInstance3D);
	mi->set_mesh(m);
	mi->set_material_override(mat);
	mi->set_position(at);
	parent->add_child(mi);
	return mi;
}

// Moves a squad of guards next to `where` (they defend it).
void station_guards(AiDirector &ai, const World &world, const Vector3 &where, int count, std::vector<Robot *> &used, Rng &rng) {
	std::vector<Robot *> pool;
	for (Robot *r : ai.robots()) {
		if (!r->alive() || r->boss || r->commander) continue;
		if (std::find(used.begin(), used.end(), r) != used.end()) continue;
		pool.push_back(r);
	}
	std::sort(pool.begin(), pool.end(), [&](Robot *a, Robot *b) {
		return flat_dist(a->get_global_position(), where) < flat_dist(b->get_global_position(), where);
	});
	for (int i = 0; i < count && i < int(pool.size()); i++) {
		Robot *r = pool[i];
		float a = rng.range(0.0f, 6.28f), d = rng.range(7.0f, 16.0f);
		Vector3 p = world.ground(where.x + std::sin(a) * d, where.z + std::cos(a) * d);
		if (world.is_water(p.x, p.z)) p = world.ground(where.x + 6.0f, where.z);
		r->set_global_position(p + Vector3(0, 0.3f, 0));
		r->spawn = p;
		r->target = p;
		r->post = where;
		r->guard = true;
		r->guard_radius = 22.0f;
		used.push_back(r);
	}
}

} // namespace

Node3D *Mission::beam(const Vector3 &at, const Color &c, float height) {
	Node3D *n = memnew(Node3D);
	root_->add_child(n);
	n->set_global_position(at);
	MeshInstance3D *b = cyl_mesh(n, 0.05f, 0.18f, height, Vector3(0, height * 0.5f, 0), Materials::glow(c, 1.6f), 6);
	b->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
	return n;
}

void Mission::setup(ZamaGame *game, const World &world, AiDirector &ai, Tanks &tanks, const LevelDef &def, uint64_t seed) {
	game_ = game;
	world_ = &world;
	ai_ = &ai;
	tanks_ = &tanks;
	def_ = def;
	root_ = memnew(Node3D);
	root_->set_name("Mission");
	game->add_child(root_);
	Rng rng(seed ^ 0x5EEDull);
	const Vector3 start = world.player_start();
	std::vector<Robot *> used;

	switch (def.objective) {
		case Objective::Assassinate: {
			// Commanders: soldiers (or robots) from squads spread over the map, far from the start.
			std::vector<Robot *> pool;
			for (Robot *r : ai.robots()) {
				if (flat_dist(r->get_global_position(), start) > 120.0f) pool.push_back(r);
			}
			std::sort(pool.begin(), pool.end(), [](Robot *a, Robot *b) { return a->is_soldier() > b->is_soldier(); });
			for (Robot *r : pool) {
				if (int(commanders_.size()) >= def.objective_count) break;
				bool spread = true;
				for (Robot *c : commanders_) spread = spread && flat_dist(c->get_global_position(), r->get_global_position()) > 90.0f;
				if (!spread) continue;
				r->make_commander();
				r->guard = true;
				r->guard_radius = 18.0f;
				commanders_.push_back(r);
				used.push_back(r);
				station_guards(ai, world, r->get_global_position(), 3, used, rng);
			}
			break;
		}
		case Objective::Sabotage: {
			for (int i = 0; i < def.objective_count; i++) {
				Vector3 p;
				for (int tries = 0; tries < 80; tries++) {
					p = world.random_land_point(rng, start, 130.0f);
					bool ok = flat_dist(p, world.village_center()) > 50.0f;
					for (const Depot &d : depots_) ok = ok && flat_dist(d.pos, p) > 90.0f;
					if (ok) break;
				}
				build_depot(p);
				station_guards(ai, world, p, 4, used, rng);
			}
			break;
		}
		case Objective::Extract: {
			// The intel case waits in the house farthest from the start.
			const auto &houses = world.houses();
			Vector3 best = world.village_center();
			float far = -1;
			for (const House &h : houses) {
				float d = flat_dist(h.center, start);
				if (d > far) { far = d; best = h.center + Basis(Vector3(0, 1, 0), h.yaw).xform(Vector3(-2.2f, 0.0f, 1.8f)); }
			}
			intel_pos_ = best + Vector3(0, 0.12f, 0);
			intel_ = memnew(Node3D);
			root_->add_child(intel_);
			intel_->set_global_position(intel_pos_);
			intel_item_ = memnew(Node3D);
			intel_->add_child(intel_item_);
			box_mesh(intel_item_, Vector3(0.5f, 0.36f, 0.12f), Vector3(0, 0.3f, 0), Materials::metal(Color(0.12f, 0.12f, 0.14f)));
			box_mesh(intel_item_, Vector3(0.18f, 0.05f, 0.04f), Vector3(0, 0.51f, 0), Materials::glow(Color(0.3f, 0.9f, 1.0f), 2.0f));
			OmniLight3D *l = memnew(OmniLight3D);
			l->set_color(Color(0.4f, 0.9f, 1.0f));
			l->set_param(Light3D::PARAM_ENERGY, 0.9f);
			l->set_param(Light3D::PARAM_RANGE, 3.0f);
			l->set_position(Vector3(0, 0.9f, 0));
			intel_->add_child(l);
			station_guards(ai, world, intel_pos_, 5, used, rng);
			// Extraction: open ground far from the house.
			for (int tries = 0; tries < 80; tries++) {
				extract_pos_ = world.random_land_point(rng, intel_pos_, 170.0f);
				if (flat_dist(extract_pos_, start) > 60.0f) break;
			}
			break;
		}
		case Objective::Survive: {
			// The radio mast stands on open ground in sight of the start.
			for (int tries = 0; tries < 80; tries++) {
				mast_pos_ = world.random_land_point(rng, start, 70.0f);
				if (flat_dist(mast_pos_, start) < 140.0f) break;
			}
			mast_ = memnew(Node3D);
			root_->add_child(mast_);
			mast_->set_global_position(mast_pos_);
			Ref<Material> steel = Materials::metal(Color(0.35f, 0.33f, 0.3f));
			cyl_mesh(mast_, 0.12f, 0.35f, 22.0f, Vector3(0, 11.0f, 0), steel, 6);
			box_mesh(mast_, Vector3(2.6f, 2.2f, 2.0f), Vector3(2.4f, 1.1f, 0), Materials::solid(Color(0.32f, 0.34f, 0.28f)));
			for (int i = 0; i < 3; i++) box_mesh(mast_, Vector3(1.8f - i * 0.4f, 0.08f, 0.08f), Vector3(0, 8.0f + i * 5.0f, 0), steel);
			mast_light_ = cyl_mesh(mast_, 0.2f, 0.2f, 0.4f, Vector3(0, 22.2f, 0), Materials::glow(Color(1, 0.15f, 0.1f), 3.0f), 8);
			zone_radius_ = 34.0f;
			// A ring of small markers shows the zone's edge.
			for (int i = 0; i < 28; i++) {
				float a = float(i) / 28.0f * 6.2832f;
				Vector3 p = world.ground(mast_pos_.x + std::sin(a) * zone_radius_, mast_pos_.z + std::cos(a) * zone_radius_);
				MeshInstance3D *m = cyl_mesh(root_, 0.06f, 0.06f, 1.2f, Vector3(), Materials::glow(Color(1.0f, 0.6f, 0.15f), 1.4f), 5);
				m->set_global_position(p + Vector3(0, 0.6f, 0));
				m->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
			}
			break;
		}
		case Objective::Boss: {
			// The Warlord: the toughest robot, grown to giant size, holding the town square.
			Robot *pick = nullptr;
			for (Robot *r : ai.robots()) {
				if (!r->is_soldier()) { pick = r; break; }
			}
			if (!pick && !ai.robots().empty()) pick = ai.robots()[0];
			if (pick) {
				Vector3 c = world.village_center();
				Vector3 p = world.ground(c.x, c.z - 6.0f);
				pick->set_global_position(p + Vector3(0, 0.5f, 0));
				pick->spawn = p;
				pick->target = p;
				pick->post = p;
				pick->guard = true;
				pick->guard_radius = 55.0f;
				pick->make_boss(3.4f, 2600.0f);
				boss_ = pick;
				boss_max_ = 2600.0f;
				used.push_back(pick);
				station_guards(ai, world, p, 8, used, rng);
			}
			break;
		}
		default: break;
	}
}

void Mission::build_depot(const Vector3 &pos) {
	Depot d;
	d.pos = pos;
	d.node = memnew(Node3D);
	root_->add_child(d.node);
	d.node->set_global_position(pos);
	// A fuel tank on legs with barrels round it, and a red beacon over it.
	Ref<Material> paint = Materials::solid(Color(0.62f, 0.12f, 0.08f), 0.6f);
	Ref<Material> steel = Materials::metal(Color(0.4f, 0.4f, 0.38f));
	MeshInstance3D *tank = cyl_mesh(d.node, 1.4f, 1.4f, 4.6f, Vector3(0, 2.2f, 0), paint, 16);
	tank->set_rotation(Vector3(0, 0, 1.5708f));
	for (int i = -1; i <= 1; i += 2) box_mesh(d.node, Vector3(0.25f, 1.0f, 2.2f), Vector3(i * 1.6f, 0.5f, 0), steel);
	box_mesh(d.node, Vector3(4.8f, 0.12f, 0.6f), Vector3(0, 3.7f, 0), Materials::solid(Color(0.9f, 0.85f, 0.75f)));
	for (int i = 0; i < 5; i++) {
		float a = float(i) * 1.25f;
		cyl_mesh(d.node, 0.3f, 0.3f, 0.9f, Vector3(std::sin(a) * 3.2f, 0.45f, std::cos(a) * 2.6f), i % 2 ? paint : steel, 10);
	}
	beam(pos + Vector3(0, 4.0f, 0), Color(1.0f, 0.25f, 0.15f), 18.0f)->reparent(d.node);
	d.body = memnew(StaticBody3D);
	d.body->set_collision_layer(LAYER_ROBOT);   // rounds hit it like an enemy
	d.body->set_collision_mask(0);
	d.node->add_child(d.body);
	Ref<CylinderShape3D> shape;
	shape.instantiate();
	shape->set_radius(1.6f);
	shape->set_height(4.4f);
	CollisionShape3D *cs = memnew(CollisionShape3D);
	cs->set_shape(shape);
	cs->set_position(Vector3(0, 2.2f, 0));
	d.body->add_child(cs);
	depots_.push_back(d);
}

void Mission::destroy_depot(Depot &d) {
	if (d.destroyed) return;
	d.destroyed = true;
	d.health = 0;
	// Burnt black, and a fireball; the blast hurts anyone close.
	Ref<Material> burnt = Materials::solid(Color(0.08f, 0.07f, 0.06f), 0.95f);
	for (int i = 0; i < d.node->get_child_count(); i++) {
		if (MeshInstance3D *m = Object::cast_to<MeshInstance3D>(d.node->get_child(i))) m->set_material_override(burnt);
		else if (Node3D *n = Object::cast_to<Node3D>(d.node->get_child(i))) { if (n != d.body) n->set_visible(false); }
	}
	d.body->set_collision_layer(LAYER_WORLD);
	int left = 0;
	for (const Depot &o : depots_) left += o.destroyed ? 0 : 1;
	game_->explosion(d.pos + Vector3(0, 2.0f, 0), 9.0f, 160.0f, true, KILL_EXPLOSION);
	game_->add_score(600, d.pos + Vector3(0, 4.0f, 0), Color(1.0f, 0.6f, 0.2f));
	game_->show_message(left > 0 ? vformat(U("FUEL DEPOT DESTROYED · %d left"), left) : String("ALL FUEL DEPOTS DESTROYED"), 3.0f);
}

bool Mission::hit(Object *collider, const Vector3 &pos, float damage) {
	for (Depot &d : depots_) {
		if (d.body != collider) continue;
		if (d.destroyed) return true;
		d.health -= damage;
		if (d.health <= 0) destroy_depot(d);
		else game_->show_message(vformat("Fuel depot hit: %d%%", int(std::max(0.0f, d.health) / 3.0f)), 1.2f);
		return true;
	}
	return false;
}

void Mission::blast(const Vector3 &at, float radius, float damage) {
	for (Depot &d : depots_) {
		if (d.destroyed) continue;
		float dist = flat_dist(d.pos, at);
		if (dist < radius + 1.6f) {
			d.health -= damage * std::clamp(1.0f - dist / (radius + 1.6f), 0.3f, 1.0f) * 2.0f;
			if (d.health <= 0) destroy_depot(d);
		}
	}
}

void Mission::alert_wave(int squads) {
	// The nearest robots that are not yet hunting get the mast's position over the radio.
	std::vector<Robot *> pool;
	for (Robot *r : ai_->robots()) {
		if (r->alive() && !r->boss && r->state != RobotState::Engage) pool.push_back(r);
	}
	std::sort(pool.begin(), pool.end(), [&](Robot *a, Robot *b) {
		return flat_dist(a->get_global_position(), mast_pos_) < flat_dist(b->get_global_position(), mast_pos_);
	});
	int n = std::min(int(pool.size()), squads * 4);
	for (int i = 0; i < n; i++) {
		Robot *r = pool[i];
		r->guard = false;
		r->last_known = mast_pos_;
		r->has_last_known = true;
		r->awareness = std::max(r->awareness, 0.8f);
		r->set_state(RobotState::Search);
	}
}

void Mission::step(float dt) {
	if (complete_ || !game_->player()) return;
	time_ += dt;
	Player *p = game_->player();
	const Vector3 feet = p->get_global_position();
	has_marker_ = false;
	in_zone_ = false;

	switch (def_.objective) {
		case Objective::Eliminate: {
			const AiStats &s = game_->ai_stats();
			if (s.robots_alive == 0 && tanks_->alive() == 0) complete_ = true;
			// The last few are marked so nobody has to comb the whole map.
			if (s.robots_alive + tanks_->alive() <= 5) {
				float best = 1e9f;
				for (Robot *r : ai_->robots()) {
					if (!r->alive()) continue;
					float d = flat_dist(r->get_global_position(), feet);
					if (d < best) { best = d; marker_ = r->chest(); marker_label_ = r->is_soldier() ? "SOLDIER" : "ROBOT"; has_marker_ = true; }
				}
				for (const Tank &t : tanks_->list()) {
					if (!t.alive()) continue;
					float d = flat_dist(t.pos, feet);
					if (d < best) { best = d; marker_ = t.pos + Vector3(0, 2.5f, 0); marker_label_ = "TANK"; has_marker_ = true; }
				}
			}
			break;
		}
		case Objective::DestroyTanks: {
			if (tanks_->alive() == 0) complete_ = true;
			float best = 1e9f;
			for (const Tank &t : tanks_->list()) {
				if (!t.alive()) continue;
				float d = flat_dist(t.pos, feet);
				if (d < best) { best = d; marker_ = t.pos + Vector3(0, 2.5f, 0); marker_label_ = "TANK"; has_marker_ = true; }
			}
			break;
		}
		case Objective::Assassinate: {
			int left = 0;
			float best = 1e9f;
			for (Robot *r : commanders_) {
				if (!r->alive()) continue;
				left++;
				float d = flat_dist(r->get_global_position(), feet);
				if (d < best) { best = d; marker_ = r->eye(); marker_label_ = "COMMANDER"; has_marker_ = true; }
			}
			if (left == 0 && !commanders_.empty()) complete_ = true;
			break;
		}
		case Objective::Sabotage: {
			int left = 0;
			float best = 1e9f;
			for (const Depot &d : depots_) {
				if (d.destroyed) continue;
				left++;
				float dist = flat_dist(d.pos, feet);
				if (dist < best) { best = dist; marker_ = d.pos + Vector3(0, 4.5f, 0); marker_label_ = "FUEL DEPOT"; has_marker_ = true; }
			}
			if (left == 0 && !depots_.empty()) complete_ = true;
			break;
		}
		case Objective::Extract: {
			if (intel_item_) intel_item_->rotate_y(dt * 1.2f);
			if (!carrying_) {
				marker_ = intel_pos_ + Vector3(0, 1.0f, 0);
				marker_label_ = "INTEL";
				has_marker_ = true;
				if (!p->is_dead() && feet.distance_to(intel_pos_) < 1.8f) {
					carrying_ = true;
					intel_->set_visible(false);
					sound().pickup(true);
					game_->add_score(500, intel_pos_ + Vector3(0, 1.5f, 0), Color(0.4f, 0.9f, 1.0f));
					game_->show_message(U("INTEL SECURED · get to the green flare"), 4.0f);
					// The alarm goes up: every enemy near the house comes looking.
					for (Robot *r : ai_->robots()) {
						if (!r->alive() || flat_dist(r->get_global_position(), intel_pos_) > 160.0f) continue;
						r->guard = false;
						r->last_known = intel_pos_;
						r->has_last_known = true;
						r->awareness = std::max(r->awareness, 0.9f);
						r->set_state(RobotState::Search);
					}
					flare_ = beam(extract_pos_, Color(0.3f, 1.0f, 0.4f), 40.0f);
					OmniLight3D *l = memnew(OmniLight3D);
					l->set_color(Color(0.4f, 1.0f, 0.5f));
					l->set_param(Light3D::PARAM_ENERGY, 2.0f);
					l->set_param(Light3D::PARAM_RANGE, 12.0f);
					l->set_position(Vector3(0, 1.5f, 0));
					flare_->add_child(l);
				}
			} else {
				marker_ = extract_pos_ + Vector3(0, 2.0f, 0);
				marker_label_ = "EXTRACTION";
				has_marker_ = true;
				zone_radius_ = 10.0f;
				if (flat_dist(feet, extract_pos_) < zone_radius_) {
					in_zone_ = true;
					hold_ += dt;
					if (hold_ >= 4.0f) complete_ = true;
				} else {
					hold_ = std::max(0.0f, hold_ - dt);
				}
			}
			break;
		}
		case Objective::Survive: {
			if (mast_light_) mast_light_->set_visible(std::fmod(time_, 1.2f) < 0.6f);
			marker_ = mast_pos_ + Vector3(0, 6.0f, 0);
			marker_label_ = "RADIO MAST";
			has_marker_ = true;
			in_zone_ = flat_dist(feet, mast_pos_) < zone_radius_;
			if (in_zone_ || p->driving()) {
				if (in_zone_) held_ += dt;
				wave_timer_ -= dt;
				if (wave_timer_ <= 0) {
					wave_++;
					wave_timer_ = std::max(18.0f, 34.0f - wave_ * 3.0f);
					alert_wave(1 + wave_ / 2);
					game_->show_message(vformat(U("WAVE %d INCOMING · hold the mast"), wave_), 3.0f);
					sound().robot_alert(mast_pos_);
				}
			}
			if (held_ >= float(def_.objective_count)) complete_ = true;
			break;
		}
		case Objective::Boss: {
			if (!boss_) { complete_ = true; break; }
			if (!boss_->alive()) { complete_ = true; break; }
			marker_ = boss_->eye() + Vector3(0, 1.5f, 0);
			marker_label_ = "WARLORD";
			has_marker_ = true;
			// Rocket salvos at the sniper when it can see him.
			rocket_timer_ -= dt;
			if (salvo_left_ > 0) {
				salvo_gap_ -= dt;
				if (salvo_gap_ <= 0) {
					salvo_left_--;
					salvo_gap_ = 0.4f;
					Vector3 lead = feet + p->get_velocity() * 0.9f;
					Rng r(uint64_t(time_ * 1000.0f) + 7);
					lead += Vector3(r.range(-3.0f, 3.0f), 0, r.range(-3.0f, 3.0f));
					game_->enemy_rocket(boss_->eye() + Vector3(0, 1.0f, 0), world_->ground(lead.x, lead.z));
				}
			} else if (rocket_timer_ <= 0 && boss_->sees_player && !p->is_dead()) {
				rocket_timer_ = boss_->health < boss_max_ * 0.5f ? 4.0f : 6.0f;   // angrier when hurt
				salvo_left_ = boss_->health < boss_max_ * 0.5f ? 4 : 3;
				salvo_gap_ = 0;
			}
			break;
		}
	}
}

String Mission::objective_line() const {
	switch (def_.objective) {
		case Objective::Eliminate: {
			const AiStats &s = game_->ai_stats();
			return vformat(U("Eliminate all enemies · %d left · tanks %d"), s.robots_alive, tanks_->alive());
		}
		case Objective::DestroyTanks: return vformat(U("Destroy the armour · tanks %d / %d"), tanks_->total() - tanks_->alive(), tanks_->total());
		case Objective::Assassinate: {
			int dead = 0;
			for (Robot *r : commanders_) dead += r->alive() ? 0 : 1;
			return vformat(U("Take out the commanders · %d / %d"), dead, int(commanders_.size()));
		}
		case Objective::Sabotage: {
			int done = 0;
			for (const Depot &d : depots_) done += d.destroyed ? 1 : 0;
			return vformat(U("Destroy the fuel depots · %d / %d"), done, int(depots_.size()));
		}
		case Objective::Extract:
			if (!carrying_) return "Find the intel case in the far house";
			return hold_ > 0 ? vformat(U("Extraction · hold %d s"), int(std::ceil(4.0f - hold_))) : String(U("Carry the intel to the green flare"));
		case Objective::Survive: {
			int left = std::max(0, def_.objective_count - int(held_));
			String t = vformat("%d:%02d", left / 60, left % 60);
			return in_zone_ ? vformat(U("Hold the radio mast · %s · wave %d"), t, wave_) : vformat(U("Get to the radio mast · %s left to hold"), t);
		}
		case Objective::Boss: return boss_ ? vformat(U("Defeat the Warlord · %d%%"), int(std::max(0.0f, boss_->health) * 100.0f / boss_max_)) : String("Defeat the Warlord");
	}
	return "";
}

String Mission::short_goal() const {
	switch (def_.objective) {
		case Objective::Eliminate: return "Eliminate every enemy and tank";
		case Objective::DestroyTanks: return vformat("Destroy all %d tanks", tanks_->total());
		case Objective::Assassinate: return vformat("Take out %d commanders (gold beams)", def_.objective_count);
		case Objective::Sabotage: return vformat("Destroy %d fuel depots (red beams)", def_.objective_count);
		case Objective::Extract: return "Steal the intel and reach the extraction flare";
		case Objective::Survive: return vformat("Hold the radio mast for %d:%02d", def_.objective_count / 60, def_.objective_count % 60);
		case Objective::Boss: return "Defeat the Warlord in the citadel";
	}
	return "";
}

} // namespace zama
