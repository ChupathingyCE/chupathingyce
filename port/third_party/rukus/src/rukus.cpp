/*
rukus.cpp: rukus.h on Jolt Physics (Jolt/, MIT, by Jorrit Rouwe and
contributors). Jolt's jobs run on the caller's thread
(JobSystemSingleThreaded); its memory goes through the hooks rukus_init is
given.

SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: MIT
*/

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/UnorderedMap.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseQuery.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/SixDOFConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/Body/BodyLockInterface.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Ragdoll/Ragdoll.h>
#include <Jolt/Skeleton/Skeleton.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <utility>

#include "rukus.h"

using namespace JPH;

namespace
{

/* ---------- the library */

bool initialized = false;
void (*log_hook)(const char *line) = nullptr;

void log_line(const char *format, ...)
{
	char line[512];
	va_list arguments;

	if (!log_hook)
		return;
	va_start(arguments, format);
	vsnprintf(line, sizeof(line), format, arguments);
	va_end(arguments);
	log_hook(line);
}

inline Vec3 vec(float const *v) { return Vec3(v[0], v[1], v[2]); }
inline Quat quat_as_given(float const *q) { return Quat(q[0], q[1], q[2], q[3]); }
inline Quat quat(float const *q) { return Quat(q[0], q[1], q[2], q[3]).Normalized(); }

inline void store(Vec3Arg v, float *out)
{
	out[0] = v.GetX();
	out[1] = v.GetY();
	out[2] = v.GetZ();
}

inline void store(QuatArg q, float *out)
{
	out[0] = q.GetX();
	out[1] = q.GetY();
	out[2] = q.GetZ();
	out[3] = q.GetW();
}

/* a 3x3 row-major matrix as Jolt's (the identity's fourth row and column) */
Mat44 matrix(float const *m)
{
	Mat44 out = Mat44::sIdentity();

	out.SetColumn3(0, Vec3(m[0], m[3], m[6]));
	out.SetColumn3(1, Vec3(m[1], m[4], m[7]));
	out.SetColumn3(2, Vec3(m[2], m[5], m[8]));
	return out;
}

/* a shape's own friction and restitution (rukus_material); the only
materials Rukus makes */
class material final : public PhysicsMaterial
{
public:
	float friction, restitution;
	material(float f, float r) : friction(f), restitution(r) {}
};

RefConst<PhysicsMaterial> material_of(struct rukus_material const *m)
{
	if (!m)
		return nullptr;
	return new material(m->friction, m->restitution);
}

/* a shape handed out: one reference added */
rukus_shape *hand_out(Shape const *shape)
{
	if (!shape)
		return nullptr;
	shape->AddRef();
	return (rukus_shape *)shape;
}

inline Shape const *shape_of(rukus_shape const *shape)
{
	return (Shape const *)shape;
}

rukus_shape *result_of(Shape::ShapeResult const &result, const char *what)
{
	if (result.HasError())
	{
		log_line("%s: %s", what, result.GetError().c_str());
		return nullptr;
	}
	return hand_out(result.Get());
}

int mesh_last_pieces = 0;

/* ---------- worlds */

/* a body's Jolt user data: the caller's 32 bits, and Rukus's above them */
const uint64 USER_MASK = 0xffffffffull;
const uint64 SHAPE_MATERIALS = 1ull << 32;

class layer_interface final : public BroadPhaseLayerInterface
{
public:
	unsigned char broad[RUKUS_LAYERS];

	uint GetNumBroadPhaseLayers() const override { return 2; }
	BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer layer) const override
	{
		return BroadPhaseLayer(layer < RUKUS_LAYERS && broad[layer] ? 1 : 0);
	}
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
	const char *GetBroadPhaseLayerName(BroadPhaseLayer layer) const override
	{
		return layer.GetValue() ? "moving" : "static";
	}
#endif
};

class object_vs_broad final : public ObjectVsBroadPhaseLayerFilter
{
public:
	/* (each layer: the broad phase layers holding a layer it meets) */
	unsigned char meets[RUKUS_LAYERS];

	bool ShouldCollide(ObjectLayer layer, BroadPhaseLayer broad_layer) const override
	{
		return layer < RUKUS_LAYERS && ((meets[layer] >> broad_layer.GetValue()) & 1);
	}
};

class object_vs_object final : public ObjectLayerPairFilter
{
public:
	unsigned int collides[RUKUS_LAYERS];

	bool ShouldCollide(ObjectLayer a, ObjectLayer b) const override
	{
		return a < RUKUS_LAYERS && b < RUKUS_LAYERS && ((collides[a] >> b) & 1);
	}
};

struct world_state;

class contacts final : public ContactListener
{
public:
	world_state *world = nullptr;

	void OnContactAdded(const Body &a, const Body &b, const ContactManifold &manifold, ContactSettings &settings) override
	{
		report(a, b, manifold, settings, true);
	}
	void OnContactPersisted(const Body &a, const Body &b, const ContactManifold &manifold, ContactSettings &settings) override
	{
		report(a, b, manifold, settings, false);
	}

	void OnContactRemoved(const SubShapeIDPair &pair) override;
	ValidateResult OnContactValidate(const Body &a, const Body &b, RVec3Arg base, const CollideShapeResult &result) override;

private:
	void report(const Body &a, const Body &b, const ContactManifold &manifold, ContactSettings &settings, bool added);
};

/* the step's temporary memory: a fixed block, and past it, should a step
need more, its own blocks */
class step_temporary final : public TempAllocator
{
public:
	JPH_OVERRIDE_NEW_DELETE

	explicit step_temporary(uint size) : primary(size) {}

	void *Allocate(uint size) override
	{
		if (size == 0)
			return nullptr;
		if (primary.CanAllocate(size))
			return primary.Allocate(size);
		return AlignedAllocate(size, JPH_RVECTOR_ALIGNMENT);
	}

	void Free(void *address, uint size) override
	{
		if (!address)
			return;
		if (primary.OwnsMemory(address))
			primary.Free(address, size);
		else
			AlignedFree(address);
	}

private:
	TempAllocatorImpl primary;
};

struct body_slot
{
	BodyID id;
	bool added;
	/* (a rig's part: the rig destroys it) */
	bool rig;
	/* (RUKUS_BODY_KEEP_CONTACTS) */
	bool keep_contacts;
	bool phantom;
};

/* a kept contact of the last step: body's, of rukus_body_contacts */
struct kept_contact
{
	int body;
	struct rukus_body_contact contact;
};

/* two bodies touching: the pairs of their parts touching. A pair whose
contacts the engine dropped as it went to sleep is kept, dormant: asleep it
is still touching, and waking, its contacts come back as the same pair's */
struct pair_state
{
	int count = 0;
	bool dormant = false;
};

/* a listener's news, held until the step is over */
struct news
{
	enum { ADDED, REMOVED, AWAKE, ASLEEP, ENTER, LEAVE } kind;
	struct rukus_contact contact;
	int body_a, body_b;
	/* (AWAKE, ASLEEP: the body, its number found when told) */
	BodyID id;
	unsigned int user;
};

/* bodies waking and sleeping: held as news (the engine's bodies are locked
as it tells) */
class activations final : public BodyActivationListener
{
public:
	world_state *world = nullptr;

	void OnBodyActivated(const BodyID &id, uint64 user) override { note(id, user, true); }
	void OnBodyDeactivated(const BodyID &id, uint64 user) override { note(id, user, false); }

private:
	void note(const BodyID &id, uint64 user, bool awake);
};

/* a body whose sleep is its own: sleep_scale not 1 */
struct sleep_watch
{
	int body;
	float scale;
	/* (over 1: how long it has been still enough) */
	float still;
};

/* who of two bodies may meet, past their layers: every body is in it.
A body outside a rig: its group its system group (0 none), its sub group
its number. A rig's part: its group RIG_GROUP and the rig's slot, its sub
group its part. Two of one nonzero system group never meet; two parts of
one rig meet by the rig's table; two bodies a joint holds apart never
meet. */
const CollisionGroup::GroupID RIG_GROUP = 0x80000000u;

class world_filter final : public GroupFilter
{
public:
	static uint64 key(uint32 a, uint32 b)
	{
		return a < b ? ((uint64)a << 32) | b : ((uint64)b << 32) | a;
	}

	unsigned int system_of(const CollisionGroup &group) const
	{
		CollisionGroup::GroupID id = group.GetGroupID();

		if (!(id & RIG_GROUP))
			return id;
		uint32 slot = id & ~RIG_GROUP;
		return slot < rigs.size() ? rigs[slot].system_group : 0;
	}

	virtual bool CanCollide(const CollisionGroup &a, const CollisionGroup &b) const override
	{
		unsigned int system_a = system_of(a), system_b = system_of(b);

		if (system_a != 0 && system_a == system_b)
			return false;
		bool rig_a = (a.GetGroupID() & RIG_GROUP) != 0, rig_b = (b.GetGroupID() & RIG_GROUP) != 0;
		if (rig_a && rig_b)
		{
			if (a.GetGroupID() != b.GetGroupID())
				return true;
			uint32 slot = a.GetGroupID() & ~RIG_GROUP;
			GroupFilterTable const *table = slot < rigs.size() ? rigs[slot].table.GetPtr() : nullptr;
			return !table || table->IsCollisionEnabled(a.GetSubGroupID(), b.GetSubGroupID());
		}
		if (rig_a || rig_b || pairs.empty())
			return true;
		uint64 pair = key(a.GetSubGroupID(), b.GetSubGroupID());
		for (uint64 held : pairs)
		{
			if (held == pair)
				return false;
		}
		return true;
	}

	struct rig
	{
		RefConst<GroupFilterTable> table;
		unsigned int system_group = 0;
	};
	Array<uint64> pairs;
	Array<rig> rigs;
};

struct joint_slot
{
	Ref<TwoBodyConstraint> constraint;
	int kind = RUKUS_JOINT_NONE;
	/* (as made, for rukus_joint_scale: the angle limits, the friction) */
	float limits[6] = {};
	float friction = 0.f;
	bool limited = false;
	int body_a = -1, body_b = -1;
	bool added = false;
	bool apart = false;
};

struct world_state
{
	explicit world_state(uint temporary_bytes) : temporary(temporary_bytes) {}

	contacts contact_listener;
	Array<Ref<Ragdoll>> rigs;
	Array<Array<int>> rig_bodies;
	layer_interface layer_map;
	object_vs_broad broad_filter;
	object_vs_object pair_filter;
	PhysicsSystem system;
	step_temporary temporary;
	JobSystemSingleThreaded jobs { cMaxPhysicsJobs };
	Array<body_slot> bodies;
	Array<joint_slot> joints;
	Ref<world_filter> filter = new world_filter;
	rukus_contact_callback callback = nullptr;
	void *callback_context = nullptr;
	/* (each body's number by its Jolt index) */
	Array<int> numbers;
	struct rukus_listener listener {};
	bool stepping = false;
	Array<kept_contact> kept;
	/* the pairs of bodies touching, with a body keeping its contacts */
	UnorderedMap<uint64, pair_state> pairs;
	/* each phantom's bodies inside: (phantom << 32 | body), the pairs of
	parts touching; and the order they came in */
	UnorderedMap<uint64, int> inside;
	Array<uint64> inside_order;
	Array<news> held;
	activations activation_listener;
	Array<sleep_watch> watched;
	float sleep_velocity = 0.f, sleep_time = 0.f;
	int (*allow)(void *context, struct rukus_body_info const *a, struct rukus_body_info const *b) = nullptr;
	void *allow_context = nullptr;
	/* the last step's groups: each body's (-1 none), and each group's
	bodies (group_bodies from group_first[g] to group_first[g + 1]) */
	Array<int> group_of;
	Array<int> group_first, group_bodies;
	/* (the step's links between awake moving bodies) */
	Array<std::pair<int, int>> links;
	bool has_profile = false;
	struct rukus_profile profile {};
};

inline world_state *state(rukus_world *world) { return (world_state *)world; }
inline world_state const *state(rukus_world const *world) { return (world_state const *)world; }

BodyID body_id(world_state const *w, int body)
{
	if (!w || body < 0 || body >= (int)w->bodies.size())
		return BodyID();
	return w->bodies[(size_t)body].id;
}

int keep(world_state *w, BodyID id, bool added, bool rig, bool keep_contacts)
{
	body_slot slot;

	slot.id = id;
	slot.added = added;
	slot.rig = rig;
	slot.keep_contacts = keep_contacts;
	slot.phantom = false;
	w->bodies.push_back(slot);
	int number = (int)w->bodies.size() - 1;
	if (w->numbers.size() <= id.GetIndex())
		w->numbers.resize(id.GetIndex() + 1, -1);
	w->numbers[id.GetIndex()] = number;
	return number;
}

/* a Jolt body's number, -1 none (gone) */
int number_of(world_state const *w, BodyID id)
{
	if (id.IsInvalid() || id.GetIndex() >= w->numbers.size())
		return -1;
	int number = w->numbers[id.GetIndex()];
	return number >= 0 && w->bodies[(size_t)number].id == id ? number : -1;
}

/* the key of a body's part: a mesh triangle's, else the leaf shape's */
unsigned int surface_of(const Body &body, const SubShapeID &part)
{
	SubShapeID remainder;
	const Shape *leaf = body.GetShape()->GetLeafShape(part, remainder);

	if (!leaf)
		return 0;
	if (leaf->GetSubType() == EShapeSubType::Mesh)
	{
		const MeshShape *mesh = static_cast<const MeshShape *>(leaf);
		uint32 key = mesh->GetTriangleUserData(remainder);
		return key ? key : (unsigned int)leaf->GetUserData();
	}
	return (unsigned int)leaf->GetUserData();
}

inline uint64 pair_key(int a, int b)
{
	return a < b ? ((uint64)(uint32)a << 32) | (uint32)b : ((uint64)(uint32)b << 32) | (uint32)a;
}

/* news for the listener: held during a step, else told at once */
void tell(world_state *w, news const &item)
{
	if (w->stepping)
	{
		w->held.push_back(item);
		return;
	}
	switch (item.kind)
	{
	case news::ADDED:
		if (w->listener.contact_added)
			w->listener.contact_added(w->listener.context, &item.contact);
		break;
	case news::REMOVED:
		if (w->listener.contact_removed)
			w->listener.contact_removed(w->listener.context, item.body_a, item.body_b);
		break;
	case news::ENTER:
		if (w->listener.phantom_enter)
			w->listener.phantom_enter(w->listener.context, item.body_a, item.body_b);
		break;
	case news::LEAVE:
		if (w->listener.phantom_leave)
			w->listener.phantom_leave(w->listener.context, item.body_a, item.body_b);
		break;
	default:
	{
		int body = number_of(w, item.id);
		if (body >= 0 && !w->bodies[(size_t)body].phantom && w->listener.activation)
			w->listener.activation(w->listener.context, body, item.user, item.kind == news::AWAKE ? 1 : 0);
		break;
	}
	}
}

void activations::note(const BodyID &id, uint64 user, bool awake)
{
	if (!world)
		return;
	news item {};
	item.kind = awake ? news::AWAKE : news::ASLEEP;
	item.id = id;
	item.user = (unsigned int)(user & 0xffffffffull);
	world->held.push_back(item);
}

/* a body going out of the world: its pairs told apart, its kept contacts
dropped */
void contacts_forget_body(world_state *w, int body)
{
	Array<uint64> gone;

	for (auto const &pair : w->pairs)
	{
		if ((int)(uint32)(pair.first >> 32) == body || (int)(uint32)pair.first == body)
			gone.push_back(pair.first);
	}
	for (uint64 key : gone)
	{
		w->pairs.erase(key);
		news item {};
		item.kind = news::REMOVED;
		item.body_a = (int)(uint32)(key >> 32);
		item.body_b = (int)(uint32)key;
		tell(w, item);
	}
	for (size_t index = 0; index < w->inside_order.size();)
	{
		uint64 key = w->inside_order[index];
		int phantom = (int)(uint32)(key >> 32), inside = (int)(uint32)key;
		if (phantom != body && inside != body)
		{
			index++;
			continue;
		}
		w->inside.erase(key);
		w->inside_order.erase(w->inside_order.begin() + (ptrdiff_t)index);
		news item {};
		item.kind = news::LEAVE;
		item.body_a = phantom;
		item.body_b = inside;
		tell(w, item);
	}
	for (size_t index = 0; index < w->kept.size();)
	{
		if (w->kept[index].body == body || w->kept[index].contact.other == body)
		{
			w->kept[index] = w->kept.back();
			w->kept.pop_back();
		}
		else
			index++;
	}
}

/* a body destroyed: told to the listener */
void tell_body_removed(world_state *w, int body, BodyID id)
{
	contacts_forget_body(w, body);
	if (w->listener.body_removed)
		w->listener.body_removed(w->listener.context, body,
			(unsigned int)(w->system.GetBodyInterfaceNoLock().GetUserData(id) & 0xffffffffull));
}

void body_info(world_state const *w, const Body &body, const SubShapeID &part, struct rukus_body_info &info)
{
	uint64 user = body.GetUserData();

	info.body = number_of(w, body.GetID());
	info.surface = surface_of(body, part);

	info.layer = (int)body.GetObjectLayer();
	info.motion = body.IsStatic() ? RUKUS_STATIC : body.IsKinematic() ? RUKUS_KINEMATIC : RUKUS_DYNAMIC;
	info.user = (unsigned int)(user & USER_MASK);
	info.friction = body.GetFriction();
	info.restitution = body.GetRestitution();
	info.has_material = 0;
	info.material.friction = info.material.restitution = 0.f;
	if (user & SHAPE_MATERIALS)
	{
		const PhysicsMaterial *m = body.GetShape()->GetMaterial(part);
		if (m && m != PhysicsMaterial::sDefault)
		{
			const material *ours = static_cast<const material *>(m);
			info.has_material = 1;
			info.material.friction = ours->friction;
			info.material.restitution = ours->restitution;
		}
	}
}

void phantom_touch(world_state *w, int phantom, int body);

/* one side's friction and restitution by the profile: its shape's material
where it has one, else its body's */
void side_of(const Body &body, const SubShapeID &part, float &friction, float &restitution)
{
	const PhysicsMaterial *m = body.GetShape()->GetMaterial(part);

	if (m && m != PhysicsMaterial::sDefault)
	{
		const material *ours = static_cast<const material *>(m);
		friction = ours->friction;
		restitution = ours->restitution;
		return;
	}
	friction = body.GetFriction();
	restitution = body.GetRestitution();
}

/* a title's rules on a contact: the two sides combined, a biped thrown by
a moving vehicle, two very unequal masses evened out */
void profile_contact(world_state *w, const Body &a, const Body &b, const ContactManifold &manifold,
	struct rukus_contact const &contact, ContactSettings &settings)
{
	struct rukus_profile const &p = w->profile;

	if (p.combine_square_root)
	{
		float fa, ra, fb, rb;
		side_of(a, manifold.mSubShapeID1, fa, ra);
		side_of(b, manifold.mSubShapeID2, fb, rb);
		settings.mCombinedFriction = sqrtf(std::max(0.f, fa * fb));
		settings.mCombinedRestitution = sqrtf(std::max(0.f, ra * rb));
	}
	if (p.vehicle_throw_speed > 0.f)
	{
		bool biped_a = contact.a.layer == p.biped_layer, biped_b = contact.b.layer == p.biped_layer;
		bool vehicle_a = contact.a.layer < 32 && ((p.vehicle_layers >> contact.a.layer) & 1);
		bool vehicle_b = contact.b.layer < 32 && ((p.vehicle_layers >> contact.b.layer) & 1);
		if ((biped_a && vehicle_b) || (biped_b && vehicle_a))
		{
			const Body &vehicle = vehicle_a ? a : b;
			RVec3 at(vec(contact.point));
			if (vehicle.GetPointVelocity(at).Length() > p.vehicle_throw_speed)
			{
				settings.mCombinedFriction = 0.f;
				settings.mCombinedRestitution = 1.f;
			}
		}
	}
	if (p.mass_ratio > 1.f && a.IsDynamic() && b.IsDynamic())
	{
		float inverse_a = a.GetMotionProperties()->GetInverseMass(), inverse_b = b.GetMotionProperties()->GetInverseMass();
		if (inverse_a > 0.f && inverse_b > 0.f)
		{
			/* (the heavier's inverse mass raised so it is mass_ratio times
			the lighter's mass) */
			float ratio = inverse_b / inverse_a;
			if (ratio > p.mass_ratio)
				settings.mInvMassScale1 = settings.mInvInertiaScale1 = ratio / p.mass_ratio;
			else if (1.f / ratio > p.mass_ratio)
				settings.mInvMassScale2 = settings.mInvInertiaScale2 = (1.f / ratio) / p.mass_ratio;
		}
	}
}
void phantom_untouch(world_state *w, int phantom, int body);

void contacts::report(const Body &a, const Body &b, const ContactManifold &manifold, ContactSettings &settings,
	bool added)
{
	if (!world)
		return;
	int number_a = number_of(world, a.GetID()), number_b = number_of(world, b.GetID());
	if (a.IsSensor() || b.IsSensor())
	{
		if (added && number_a >= 0 && number_b >= 0)
			phantom_touch(world, a.IsSensor() ? number_a : number_b, a.IsSensor() ? number_b : number_a);
		return;
	}
	/* (the step's links, for its groups) */
	if (number_a >= 0 && number_b >= 0 && a.IsDynamic() && b.IsDynamic())
		world->links.push_back(std::make_pair(number_a, number_b));
	bool keep_a = number_a >= 0 && world->bodies[(size_t)number_a].keep_contacts;
	bool keep_b = number_b >= 0 && world->bodies[(size_t)number_b].keep_contacts;
	if (!world->callback && !world->has_profile && !keep_a && !keep_b)
		return;
	struct rukus_contact contact;
	RVec3 at = manifold.GetWorldSpaceContactPointOn1(0);

	contact.added = added ? 1 : 0;
	body_info(world, a, manifold.mSubShapeID1, contact.a);
	body_info(world, b, manifold.mSubShapeID2, contact.b);
	store(Vec3(at), contact.point);
	store(manifold.mWorldSpaceNormal, contact.normal);
	store(-manifold.mWorldSpaceNormal, contact.reversed_normal);
	contact.closing_speed = (a.GetPointVelocity(at) - b.GetPointVelocity(at)).Dot(manifold.mWorldSpaceNormal);
	contact.depth = manifold.mPenetrationDepth;
	if (world->has_profile)
		profile_contact(world, a, b, manifold, contact, settings);
	if (world->callback)
		world->callback(world->callback_context, &contact, &settings.mCombinedFriction, &settings.mCombinedRestitution);
	if (!keep_a && !keep_b)
		return;
	/* (new to the pair of bodies, or back from sleep) */
	bool fresh = added;
	if (added && contact.a.body >= 0 && contact.b.body >= 0)
	{
		auto found = world->pairs.try_emplace(pair_key(contact.a.body, contact.b.body), pair_state());
		pair_state &pair = found.first->second;

		if (pair.dormant)
			fresh = false;
		else if (pair.count == 0)
		{
			news item {};
			item.kind = news::ADDED;
			item.contact = contact;
			tell(world, item);
		}
		pair.count++;
	}
	for (int side = 0; side < 2; side++)
	{
		if (!(side ? keep_b : keep_a))
			continue;
		struct rukus_body_info const &self = side ? contact.b : contact.a, &other = side ? contact.a : contact.b;
		kept_contact item;

		item.body = self.body;
		item.contact.other = other.body;
		item.contact.other_user = other.user;
		item.contact.surface = self.surface;
		item.contact.other_surface = other.surface;
		item.contact.added = fresh ? 1 : 0;
		/* (the point on b: a's moved along the normal by the depth) */
		if (side)
			store(Vec3(manifold.GetWorldSpaceContactPointOn2(0)), item.contact.point);
		else
			memcpy(item.contact.point, contact.point, sizeof(contact.point));
		/* (the normal runs from a toward b: out of the other toward this one
		is b's, the reverse a's) */
		memcpy(item.contact.normal, side ? contact.normal : contact.reversed_normal, sizeof(contact.normal));
		item.contact.depth = contact.depth;
		item.contact.closing_speed = contact.closing_speed;
		item.contact.friction = settings.mCombinedFriction;
		item.contact.restitution = settings.mCombinedRestitution;
		world->kept.push_back(item);
	}
}

/* a body's part came into a phantom: told when it is its first */
void phantom_touch(world_state *w, int phantom, int body)
{
	uint64 key = ((uint64)(uint32)phantom << 32) | (uint32)body;
	auto found = w->inside.try_emplace(key, 0);

	if (found.first->second++ > 0)
		return;
	w->inside_order.push_back(key);
	news item {};
	item.kind = news::ENTER;
	item.body_a = phantom;
	item.body_b = body;
	tell(w, item);
}

void phantom_untouch(world_state *w, int phantom, int body)
{
	uint64 key = ((uint64)(uint32)phantom << 32) | (uint32)body;
	auto found = w->inside.find(key);

	if (found == w->inside.end() || --found->second > 0)
		return;
	w->inside.erase(found);
	for (size_t index = 0; index < w->inside_order.size(); index++)
	{
		if (w->inside_order[index] == key)
		{
			w->inside_order.erase(w->inside_order.begin() + (ptrdiff_t)index);
			break;
		}
	}
	news item {};
	item.kind = news::LEAVE;
	item.body_a = phantom;
	item.body_b = body;
	tell(w, item);
}

ValidateResult contacts::OnContactValidate(const Body &a, const Body &b, RVec3Arg,
	const CollideShapeResult &result)
{
	if (!world || !world->allow)
		return ValidateResult::AcceptContact;
	struct rukus_body_info info_a, info_b;

	body_info(world, a, result.mSubShapeID1, info_a);
	body_info(world, b, result.mSubShapeID2, info_b);
	info_a.has_material = info_b.has_material = 0;
	return world->allow(world->allow_context, &info_a, &info_b) ? ValidateResult::AcceptContact :
		ValidateResult::RejectContact;
}

/* before a step: every awake moving body's speed and spin held to the
profile's caps */
void profile_caps(world_state *w)
{
	float top_speed = w->profile.top_speed, top_spin = w->profile.top_spin;

	if (!(top_speed > 0.f) && !(top_spin > 0.f))
		return;
	BodyIDVector active;
	w->system.GetActiveBodies(EBodyType::RigidBody, active);
	BodyLockInterfaceNoLock const &locks = w->system.GetBodyLockInterfaceNoLock();
	for (BodyID id : active)
	{
		BodyLockWrite lock(locks, id);
		if (!lock.Succeeded() || !lock.GetBody().IsDynamic())
			continue;
		Body &body = lock.GetBody();
		Vec3 linear = body.GetLinearVelocity(), angular = body.GetAngularVelocity();
		if (top_speed > 0.f && linear.LengthSq() > top_speed * top_speed)
			body.SetLinearVelocity(linear * (top_speed / linear.Length()));
		if (top_spin > 0.f && angular.LengthSq() > top_spin * top_spin)
			body.SetAngularVelocity(angular * (top_spin / angular.Length()));
	}
}

/* after a step: the watched bodies' own sleep. Over 1, one still enough
for the world's sleep_time is put to sleep; under 1, one not still enough
has its engine's count started again, so it stays awake. */
void sleep_settle(world_state *w, float dt)
{
	BodyLockInterfaceNoLock const &locks = w->system.GetBodyLockInterfaceNoLock();
	Array<BodyID> to_sleep;

	for (sleep_watch &watch : w->watched)
	{
		BodyID id = body_id(w, watch.body);
		BodyLockWrite lock(locks, id);
		if (!lock.Succeeded())
			continue;
		Body &body = lock.GetBody();
		if (!body.IsActive() || !body.IsDynamic() || !body.GetAllowSleeping())
		{
			watch.still = 0.f;
			continue;
		}
		/* (its fastest point, about: the spin at its bounds' corner) */
		float reach = body.GetShape()->GetLocalBounds().GetExtent().Length();
		float speed = body.GetLinearVelocity().Length() + body.GetAngularVelocity().Length() * reach;
		float limit = w->sleep_velocity * watch.scale;
		if (watch.scale < 1.f)
		{
			if (speed > limit)
				body.ResetSleepTimer();
			continue;
		}
		if (speed < limit)
		{
			watch.still += dt;
			if (watch.still >= w->sleep_time)
			{
				to_sleep.push_back(id);
				watch.still = 0.f;
			}
		}
		else
			watch.still = 0.f;
	}
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	for (BodyID id : to_sleep)
		bodies.DeactivateBody(id);
}

/* after a step: the groups of awake moving bodies, by the step's contacts,
the joints and the rigs */
void groups_settle(world_state *w)
{
	for (size_t index = 0; index < w->group_bodies.size(); index++)
		w->group_of[(size_t)w->group_bodies[index]] = -1;
	w->group_first.clear();
	w->group_bodies.clear();
	if (w->group_of.size() < w->bodies.size())
		w->group_of.resize(w->bodies.size(), -1);
	BodyIDVector active;
	w->system.GetActiveBodies(EBodyType::RigidBody, active);
	/* (a union of sets over the awake moving bodies' numbers; group_of holds
	each one's parent meanwhile, -2 - parent) */
	Array<int> awake;
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	for (BodyID id : active)
	{
		int number = number_of(w, id);
		if (number < 0 || bodies.GetMotionType(id) != EMotionType::Dynamic)
			continue;
		awake.push_back(number);
		w->group_of[(size_t)number] = -2 - number;
	}
	auto root = [&](int x)
	{
		while (-2 - w->group_of[(size_t)x] != x)
		{
			int parent = -2 - w->group_of[(size_t)x];
			w->group_of[(size_t)x] = w->group_of[(size_t)parent];
			x = parent;
		}
		return x;
	};
	auto join = [&](int a, int b)
	{
		if (a < 0 || b < 0 || w->group_of[(size_t)a] > -2 || w->group_of[(size_t)b] > -2)
			return;
		int ra = root(a), rb = root(b);
		if (ra != rb)
			w->group_of[(size_t)std::max(ra, rb)] = -2 - std::min(ra, rb);
	};
	for (std::pair<int, int> const &link : w->links)
		join(link.first, link.second);
	for (joint_slot const &joint : w->joints)
	{
		if (joint.constraint && joint.added && joint.constraint->GetEnabled() && joint.body_b >= 0)
			join(joint.body_a, joint.body_b);
	}
	for (Array<int> const &rig : w->rig_bodies)
	{
		for (size_t part = 1; part < rig.size(); part++)
			join(rig[0], rig[part]);
	}
	w->links.clear();
	/* (each root's group numbered by the order its bodies come in) */
	Array<int> roots((size_t)awake.size());
	for (size_t index = 0; index < awake.size(); index++)
		roots[index] = root(awake[index]);
	Array<int> order((size_t)awake.size());
	for (size_t index = 0; index < awake.size(); index++)
		order[index] = (int)index;
	std::sort(order.begin(), order.end(), [&](int x, int y)
		{ return roots[(size_t)x] < roots[(size_t)y] || (roots[(size_t)x] == roots[(size_t)y] && awake[(size_t)x] < awake[(size_t)y]); });
	int last_root = -1;
	for (int index : order)
	{
		if (roots[(size_t)index] != last_root)
		{
			w->group_first.push_back((int)w->group_bodies.size());
			last_root = roots[(size_t)index];
		}
		w->group_bodies.push_back(awake[(size_t)index]);
	}
	w->group_first.push_back((int)w->group_bodies.size());
	for (size_t group = 0; group + 1 < w->group_first.size(); group++)
	{
		for (int at = w->group_first[group]; at < w->group_first[group + 1]; at++)
			w->group_of[(size_t)w->group_bodies[(size_t)at]] = (int)group;
	}
}

void contacts::OnContactRemoved(const SubShapeIDPair &pair)
{
	if (!world)
		return;
	int a = number_of(world, pair.GetBody1ID()), b = number_of(world, pair.GetBody2ID());
	if (a < 0 || b < 0)
		return;
	if (world->bodies[(size_t)a].phantom || world->bodies[(size_t)b].phantom)
	{
		bool phantom_a = world->bodies[(size_t)a].phantom;
		phantom_untouch(world, phantom_a ? a : b, phantom_a ? b : a);
		return;
	}
	auto found = world->pairs.find(pair_key(a, b));
	if (found != world->pairs.end() && found->second.count > 0)
		found->second.count--;
	/* (the pair's last: apart, or asleep; pairs_settle tells which, after
	the step) */
}

/* after a step: a pair with none of its parts touching is apart, told so,
unless both its bodies are asleep (or one asleep, the other never awake):
then it is dormant. A dormant pair with a body awake again and still no
part touching is apart. */
void pairs_settle(world_state *w)
{
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	Array<uint64> apart;

	for (auto &pair : w->pairs)
	{
		pair_state &state = pair.second;
		if (state.count > 0)
		{
			state.dormant = false;
			continue;
		}
		BodyID a = w->bodies[(size_t)(uint32)(pair.first >> 32)].id, b = w->bodies[(size_t)(uint32)pair.first].id;
		bool awake = bodies.IsActive(a) || bodies.IsActive(b);
		if (awake)
			apart.push_back(pair.first);
		else
			state.dormant = true;
	}
	for (uint64 key : apart)
	{
		w->pairs.erase(key);
		news item {};
		item.kind = news::REMOVED;
		item.body_a = (int)(uint32)(key >> 32);
		item.body_b = (int)(uint32)key;
		w->held.push_back(item);
	}
}

Ragdoll *rig_of(world_state const *w, int rig)
{
	if (!w || rig < 0 || rig >= (int)w->rigs.size())
		return nullptr;
	return w->rigs[(size_t)rig];
}

/* the joints between parts a and b of a tree (parents before children),
up to most; most + 1 when further */
int tree_distance(struct rukus_rig_part const *parts, int a, int b, int most)
{
	for (int up_a = 0, x = a; up_a <= most && x >= 0; up_a++, x = parts[x].parent)
	{
		for (int up_b = 0, y = b; up_a + up_b <= most && y >= 0; up_b++, y = parts[y].parent)
		{
			if (x == y)
				return up_a + up_b;
		}
	}
	return most + 1;
}

/* a joint let go and forgotten */
void joint_drop(world_state *w, int joint)
{
	joint_slot &slot = w->joints[(size_t)joint];

	if (!slot.constraint)
		return;
	if (slot.added)
		w->system.RemoveConstraint(slot.constraint);
	if (slot.apart)
	{
		uint64 pair = world_filter::key((uint32)slot.body_a, (uint32)slot.body_b);
		Array<uint64> &pairs = w->filter->pairs;

		for (size_t index = 0; index < pairs.size(); index++)
		{
			if (pairs[index] == pair)
			{
				pairs[index] = pairs.back();
				pairs.pop_back();
				break;
			}
		}
	}
	slot = joint_slot();
}

/* the joints of a body that is going */
void joints_drop_of_body(world_state *w, int body)
{
	for (size_t joint = 0; joint < w->joints.size(); joint++)
	{
		if (w->joints[joint].constraint && (w->joints[joint].body_a == body || w->joints[joint].body_b == body))
			joint_drop(w, (int)joint);
	}
}

/* a direction square to axis, nearest to normal */
Vec3 square_to(Vec3Arg axis, Vec3Arg normal)
{
	Vec3 out = normal - axis * axis.Dot(normal);

	return out.LengthSq() > 1.0e-12f ? out.Normalized() : axis.GetNormalizedPerpendicular();
}

/* ---------- queries */

class query_layers final : public ObjectLayerFilter
{
public:
	unsigned int layers = 0;
	bool ShouldCollide(ObjectLayer layer) const override
	{
		return layers == 0 || (layer < 32 && ((layers >> layer) & 1));
	}
};

class query_bodies final : public BodyFilter
{
public:
	BodyID ignore;
	unsigned int ignore_system_group = 0;
	bool phantoms = false;
	bool ShouldCollide(const BodyID &id) const override { return id != ignore; }
	bool ShouldCollideLocked(const Body &body) const override
	{
		if (!phantoms && body.IsSensor())
			return false;
		CollisionGroup::GroupID group = body.GetCollisionGroup().GetGroupID();
		return ignore_system_group == 0 || (group & RIG_GROUP) || group != ignore_system_group;
	}
};

class only_body final : public BodyFilter
{
public:
	BodyID body;
	bool ShouldCollide(const BodyID &id) const override { return id == body; }
};

struct query
{
	query_layers layers;
	query_bodies bodies;

	query(world_state const *w, struct rukus_query_filter const *filter)
	{
		if (!filter)
			return;
		layers.layers = filter->layers;
		bodies.ignore = body_id(w, filter->ignore_body);
		bodies.ignore_system_group = filter->ignore_system_group;
		bodies.phantoms = filter->phantoms != 0;
	}
};

/* a hit told: the body's number, user value, surface and normal there */
void hit_of(world_state *w, BodyID id, SubShapeID part, RVec3Arg point, Vec3Arg normal_in, bool surface_normal,
	float fraction, struct rukus_hit *hit)
{
	hit->fraction = fraction;
	store(Vec3(point), hit->point);
	hit->body = number_of(w, id);
	hit->user = 0;
	hit->surface = 0;
	Vec3 normal = normal_in;
	BodyLockRead lock(w->system.GetBodyLockInterfaceNoLock(), id);
	if (lock.Succeeded())
	{
		const Body &body = lock.GetBody();
		hit->user = (unsigned int)(body.GetUserData() & USER_MASK);
		hit->surface = surface_of(body, part);
		if (surface_normal)
			normal = body.GetWorldSpaceSurfaceNormal(part, point);
	}
	store(normal.NormalizedOr(Vec3::sAxisZ()), hit->normal);
}

}

extern "C" {

/* ---------- the library */

int rukus_init(struct rukus_hooks const *hooks)
{
	if (initialized)
		return 1;
	RegisterDefaultAllocator();
	if (hooks)
	{
		if (hooks->allocate)
			Allocate = hooks->allocate;
		if (hooks->reallocate)
			Reallocate = hooks->reallocate;
		if (hooks->free)
			Free = hooks->free;
		if (hooks->aligned_allocate)
			AlignedAllocate = hooks->aligned_allocate;
		if (hooks->aligned_free)
			AlignedFree = hooks->aligned_free;
		log_hook = hooks->log;
	}
	Trace = log_line;
	Factory::sInstance = new Factory();
	RegisterTypes();
	initialized = true;
	return 1;
}

int rukus_initialized(void)
{
	return initialized;
}

/* ---------- math */

void rukus_quat_normalize(float const in[4], float out[4])
{
	store(quat(in), out);
}

void rukus_quat_from_to(float const from[3], float const to[3], float out[4])
{
	store(Quat::sFromTo(vec(from), vec(to)), out);
}

void rukus_quat_rotation(float const axis[3], float angle, float out[4])
{
	store(Quat::sRotation(vec(axis), angle), out);
}

/* ---------- shapes */

rukus_shape *rukus_shape_sphere(float radius, struct rukus_material const *m)
{
	if (!(radius > 0.f))
		return nullptr;
	return hand_out(new SphereShape(radius, material_of(m)));
}

rukus_shape *rukus_shape_box(float const half[3], float convex_radius, struct rukus_material const *m)
{
	return hand_out(new BoxShape(vec(half), convex_radius, material_of(m)));
}

rukus_shape *rukus_shape_capsule(float half_height, float radius, struct rukus_material const *m)
{
	if (!(radius > 0.f))
		return nullptr;
	return hand_out(new CapsuleShape(half_height, radius, material_of(m)));
}

rukus_shape *rukus_shape_capsule_between(float const a[3], float const b[3], float radius,
	struct rukus_material const *m, float position[3], float rotation[4])
{
	if (!(radius > 0.f))
		return nullptr;
	Vec3 from = vec(a), to = vec(b), axis = to - from;
	float length = axis.Length();

	store(0.5f * (from + to), position);
	if (length < 1.0e-4f)
	{
		store(Quat::sIdentity(), rotation);
		return hand_out(new SphereShape(radius, material_of(m)));
	}
	store(Quat::sFromTo(Vec3::sAxisY(), axis / length), rotation);
	return hand_out(new CapsuleShape(0.5f * length, radius, material_of(m)));
}

rukus_shape *rukus_shape_cylinder(float half_height, float radius, float convex_radius)
{
	return hand_out(new CylinderShape(half_height, radius, convex_radius));
}

rukus_shape *rukus_shape_hull(float const *points, int point_count, float convex_radius, struct rukus_material const *m)
{
	if (!points || point_count <= 0)
		return nullptr;
	Array<Vec3> hull_points;
	hull_points.reserve((size_t)point_count);
	for (int index = 0; index < point_count; index++)
		hull_points.push_back(vec(points + 3 * index));
	ConvexHullShapeSettings settings(hull_points, convex_radius, material_of(m));
	return result_of(settings.Create(), "hull");
}

rukus_shape *rukus_shape_spheres(float const *centres, float const *radii, int count, struct rukus_material const *m)
{
	if (!centres || !radii || count <= 0)
		return nullptr;
	RefConst<PhysicsMaterial> made = material_of(m);
	if (count == 1)
	{
		Ref<Shape> one = new SphereShape(radii[0], made);
		if (centres[0] == 0.f && centres[1] == 0.f && centres[2] == 0.f)
			return hand_out(one);
		return result_of(RotatedTranslatedShapeSettings(vec(centres), Quat::sIdentity(), one).Create(), "spheres");
	}
	StaticCompoundShapeSettings compound;
	for (int index = 0; index < count; index++)
		compound.AddShape(vec(&centres[3 * index]), Quat::sIdentity(), new SphereShape(radii[index], made));
	return result_of(compound.Create(), "spheres");
}

/* one part of a physics model: its shape, where it sits and how it turns;
nullptr none */
static rukus_shape *model_part(struct rukus_model_shape const &in, float at[3], float turn[4])
{
	struct rukus_material const *m = &in.material;

	at[0] = at[1] = at[2] = 0.f;
	turn[0] = turn[1] = turn[2] = 0.f;
	turn[3] = 1.f;
	switch (in.type)
	{
	case RUKUS_MODEL_SPHERE:
		if (!(in.radius > 0.f))
			return nullptr;
		std::memcpy(at, in.a, 3 * sizeof(float));
		return rukus_shape_sphere(in.radius, m);
	case RUKUS_MODEL_PILL:
		if (!(in.radius > 0.f))
			return nullptr;
		return rukus_shape_capsule_between(in.a, in.b, in.radius, m, at, turn);
	case RUKUS_MODEL_BOX:
	{
		/* (the solid's outside: the core and its rounding; the engine's box
		rounds inside its outside, by the same radius, or its own 0.05 m, at
		most half the thinnest side) */
		float half[3] = { in.half[0] + in.radius, in.half[1] + in.radius, in.half[2] + in.radius };
		float least = std::min(half[0], std::min(half[1], half[2]));
		if (!(least > 0.f))
			return nullptr;
		float rounding = in.radius > 0.f ? in.radius : std::min(0.05f, 0.5f * least);
		std::memcpy(at, in.position, 3 * sizeof(float));
		rukus_quat_normalize(in.rotation, turn);
		return rukus_shape_box(half, std::min(rounding, 0.5f * least), m);
	}
	case RUKUS_MODEL_HULL:
		if (!in.points || in.point_count < 4)
			return nullptr;
		return rukus_shape_hull(in.points, in.point_count, in.radius > 0.f ? in.radius : 0.02f, m);
	default:
		return nullptr;
	}
}

rukus_shape *rukus_shape_model(struct rukus_model_shape const *parts, int count, float const center_of_mass[3])
{
	if (!parts || count <= 0)
		return nullptr;
	Array<rukus_compound_part> made;
	for (int index = 0; index < count; index++)
	{
		rukus_compound_part part;
		part.shape = model_part(parts[index], part.position, part.rotation);
		if (!part.shape)
		{
			log_line("model part %d: none", index);
			continue;
		}
		rukus_shape_set_key(part.shape, parts[index].key);
		made.push_back(part);
	}
	if (made.empty())
		return nullptr;
	rukus_shape *whole;
	if (made.size() == 1)
	{
		rukus_compound_part &one = made[0];
		bool placed = one.position[0] == 0.f && one.position[1] == 0.f && one.position[2] == 0.f &&
			one.rotation[0] == 0.f && one.rotation[1] == 0.f && one.rotation[2] == 0.f;
		if (placed)
			whole = one.shape;
		else
		{
			whole = rukus_shape_transformed(one.shape, one.position, one.rotation);
			rukus_shape_release(one.shape);
		}
	}
	else
	{
		whole = rukus_shape_compound(made.data(), (int)made.size());
		for (rukus_compound_part &part : made)
			rukus_shape_release(part.shape);
	}
	if (!whole || !center_of_mass)
		return whole;
	/* (the model's centre of mass: the shape's own moved to it, the shape
	where it was) */
	float own[3], offset[3];
	rukus_shape_center_of_mass(whole, own);
	for (int k = 0; k < 3; k++)
		offset[k] = center_of_mass[k] - own[k];
	rukus_shape *moved = rukus_shape_offset_center_of_mass(whole, offset);
	rukus_shape_release(whole);
	return moved;
}

rukus_shape *rukus_shape_transformed(rukus_shape *shape, float const position[3], float const rotation[4])
{
	if (!shape)
		return nullptr;
	return hand_out(new RotatedTranslatedShape(vec(position), quat_as_given(rotation), shape_of(shape)));
}

rukus_shape *rukus_shape_compound(struct rukus_compound_part const *parts, int count)
{
	if (!parts || count < 1)
		return nullptr;
	StaticCompoundShapeSettings compound;
	for (int index = 0; index < count; index++)
	{
		if (!parts[index].shape)
			return nullptr;
		compound.AddShape(vec(parts[index].position), quat_as_given(parts[index].rotation), shape_of(parts[index].shape));
	}
	return result_of(compound.Create(), "compound");
}

rukus_shape *rukus_shape_mesh(float const *vertices, int vertex_count, int const *triangles, int triangle_count,
	struct rukus_mesh_options const *options)
{
	int piece_most = options && options->piece_triangles > 0 ? options->piece_triangles : triangle_count;
	Array<int> order;
	Array<std::pair<int, int>> pieces, stack;

	mesh_last_pieces = 0;
	if (!vertices || !triangles || vertex_count <= 0 || triangle_count <= 0)
		return nullptr;
	/* (the triangles ordered into pieces of at most piece_most, each split at
	the median of its triangles' centres along its longest side) */
	order.resize((size_t)triangle_count);
	for (int index = 0; index < triangle_count; index++)
		order[(size_t)index] = index;
	stack.push_back(std::make_pair(0, triangle_count));
	while (!stack.empty())
	{
		std::pair<int, int> range = stack.back();
		stack.pop_back();
		if (range.second - range.first <= piece_most)
		{
			pieces.push_back(range);
			continue;
		}
		float low[3] = { 1e30f, 1e30f, 1e30f }, high[3] = { -1e30f, -1e30f, -1e30f };
		for (int k = range.first; k < range.second; k++)
		{
			int const *t = &triangles[3 * order[(size_t)k]];
			for (int axis = 0; axis < 3; axis++)
			{
				float centre = vertices[3 * t[0] + axis] + vertices[3 * t[1] + axis] + vertices[3 * t[2] + axis];
				low[axis] = std::min(low[axis], centre);
				high[axis] = std::max(high[axis], centre);
			}
		}
		int axis = 0;
		for (int a = 1; a < 3; a++)
		{
			if (high[a] - low[a] > high[axis] - low[axis])
				axis = a;
		}
		int middle = range.first + (range.second - range.first) / 2;
		std::nth_element(order.begin() + range.first, order.begin() + middle, order.begin() + range.second,
			[&](int a, int b)
			{
				int const *ta = &triangles[3 * a], *tb = &triangles[3 * b];
				float ca = vertices[3 * ta[0] + axis] + vertices[3 * ta[1] + axis] + vertices[3 * ta[2] + axis];
				float cb = vertices[3 * tb[0] + axis] + vertices[3 * tb[1] + axis] + vertices[3 * tb[2] + axis];
				return ca < cb || (ca == cb && a < b);
			});
		stack.push_back(std::make_pair(middle, range.second));
		stack.push_back(std::make_pair(range.first, middle));
	}

	Array<int> remap((size_t)vertex_count, -1);
	StaticCompoundShapeSettings compound;
	ShapeRefC whole;
	for (std::pair<int, int> const &piece : pieces)
	{
		if (options && options->stop && options->stop(options->context))
			return nullptr;
		VertexList points;
		IndexedTriangleList list;

		list.reserve((size_t)(piece.second - piece.first));
		for (int k = piece.first; k < piece.second; k++)
		{
			int const *t = &triangles[3 * order[(size_t)k]];
			int corner[3];
			for (int c = 0; c < 3; c++)
			{
				int v = t[c] >= 0 && t[c] < vertex_count ? t[c] : 0;
				if (remap[(size_t)v] < 0)
				{
					remap[(size_t)v] = (int)points.size();
					points.push_back(Float3(vertices[3 * v], vertices[3 * v + 1], vertices[3 * v + 2]));
				}
				corner[c] = remap[(size_t)v];
			}
			list.push_back(IndexedTriangle((uint32)corner[0], (uint32)corner[1], (uint32)corner[2], 0,
				options && options->surface ? options->surface[order[(size_t)k]] : 0));
		}
		/* (the remap made ready for the next piece) */
		for (int k = piece.first; k < piece.second; k++)
		{
			int const *t = &triangles[3 * order[(size_t)k]];
			for (int c = 0; c < 3; c++)
				remap[(size_t)(t[c] >= 0 && t[c] < vertex_count ? t[c] : 0)] = -1;
		}
		MeshShapeSettings settings(std::move(points), std::move(list));
		settings.mPerTriangleUserData = options && options->surface;
		Shape::ShapeResult shape = settings.Create();
		if (shape.HasError())
		{
			/* (a piece all of degenerate triangles has none to keep) */
			log_line("mesh: %s", shape.GetError().c_str());
			continue;
		}
		if (pieces.size() == 1)
			whole = shape.Get();
		else
			compound.AddShape(Vec3::sZero(), Quat::sIdentity(), shape.Get());
	}
	if (options && options->stop && options->stop(options->context))
		return nullptr;
	if (pieces.size() > 1)
	{
		if (compound.mSubShapes.empty())
			return nullptr;
		mesh_last_pieces = (int)compound.mSubShapes.size();
		if (compound.mSubShapes.size() == 1)
			return hand_out(compound.mSubShapes[0].mShapePtr);
		Shape::ShapeResult shape = compound.Create();
		if (shape.HasError())
		{
			log_line("mesh: %s", shape.GetError().c_str());
			return nullptr;
		}
		whole = shape.Get();
	}
	else if (whole)
		mesh_last_pieces = 1;
	return hand_out(whole);
}

int rukus_shape_mesh_last_pieces(void)
{
	return mesh_last_pieces;
}

rukus_shape *rukus_shape_offset_center_of_mass(rukus_shape *shape, float const offset[3])
{
	if (!shape)
		return nullptr;
	OffsetCenterOfMassShapeSettings settings(vec(offset), shape_of(shape));
	return result_of(settings.Create(), "centre of mass");
}

void rukus_shape_center_of_mass(rukus_shape const *shape, float center[3])
{
	store(shape ? shape_of(shape)->GetCenterOfMass() : Vec3::sZero(), center);
}

void rukus_shape_inertia(rukus_shape const *shape, float mass, float inertia[9])
{
	std::memset(inertia, 0, 9 * sizeof(float));
	if (!shape)
		return;
	MassProperties own = shape_of(shape)->GetMassProperties();
	own.ScaleToMass(mass);
	for (int row = 0; row < 3; row++)
		for (int column = 0; column < 3; column++)
			inertia[3 * row + column] = own.mInertia(row, column);
}

/* (the leaf inside a moved, turned or offset shape) */
static Shape *key_holder(rukus_shape const *shape)
{
	Shape const *at = shape_of(shape);

	while (at && at->GetType() == EShapeType::Decorated)
		at = static_cast<DecoratedShape const *>(at)->GetInnerShape();
	return const_cast<Shape *>(at);
}

void rukus_shape_set_key(rukus_shape *shape, unsigned int key)
{
	Shape *holder = key_holder(shape);

	if (holder)
		holder->SetUserData(key);
}

unsigned int rukus_shape_key(rukus_shape const *shape)
{
	Shape const *holder = key_holder(shape);

	return holder ? (unsigned int)holder->GetUserData() : 0;
}

void rukus_shape_release(rukus_shape *shape)
{
	if (shape)
		shape_of(shape)->Release();
}

/* ---------- worlds */

void rukus_world_desc_init(struct rukus_world_desc *desc)
{
	std::memset(desc, 0, sizeof(*desc));
}

/* a table's two layers kept apart, both ways */
static void apart(struct rukus_profile *p, int a, int b)
{
	p->collides[a] &= ~(1u << b);
	p->collides[b] &= ~(1u << a);
}

/* a layer that meets only those of mask (and they it) */
static void only(struct rukus_profile *p, int layer, unsigned int mask, int layers)
{
	for (int other = 0; other < layers; other++)
	{
		if (!((mask >> other) & 1))
			apart(p, layer, other);
	}
}

#define BIT(n) (1u << (n))

int rukus_profile_get(int title, struct rukus_profile *p)
{
	if (!p)
		return 0;
	const float wu = 3.048f;
	struct rukus_profile made;
	std::memset(&made, 0, sizeof(made));
	made.title = title;
	made.metres_per_unit = wu;
	made.gravity = 4.1712594f * wu;
	made.tick = 1.f / 30.f;
	made.top_speed = 100.f * wu;
	made.top_spin = 50.f;
	made.tolerance = 0.0328f * wu;
	made.combine_square_root = 1;
	/* (the iterations and the stillness BirchWood's Halo 2 mode runs at:
	the engine's sleep threshold doubled, 6 and 1 iterations) */
	made.velocity_steps = 6;
	made.position_steps = 1;
	made.sleep_velocity = 0.06f;
	made.sleep_time = 0.5f;
	switch (title)
	{
	case RUKUS_TITLE_HALO2:
	{
		/* (BEHAVIOR-H2 1.2: everything meets everything but these) */
		const int layers = RUKUS_H2_PHANTOM + 1;
		for (int layer = 0; layer < layers; layer++)
			made.collides[layer] = (1u << layers) - 1u;
		for (int layer : { RUKUS_H2_BIPED, RUKUS_H2_CREATURE, RUKUS_H2_VEHICLE, RUKUS_H2_VEHICLE_NO_LEVEL })
			apart(&made, RUKUS_H2_CRATE_SMALL, layer);
		apart(&made, RUKUS_H2_CREATURE, RUKUS_H2_CREATURE);
		apart(&made, RUKUS_H2_CREATURE, RUKUS_H2_BIPED);
		for (int layer : { RUKUS_H2_BIPED, RUKUS_H2_CREATURE, RUKUS_H2_VEHICLE, RUKUS_H2_VEHICLE_NO_LEVEL,
				RUKUS_H2_CRATE_SMALL, RUKUS_H2_CRATE_MEDIUM })
			apart(&made, RUKUS_H2_DEAD, layer);
		only(&made, RUKUS_H2_DEAD_AT_REST, BIT(RUKUS_H2_LEVEL), layers);
		apart(&made, RUKUS_H2_MACHINE_NO_LEVEL, RUKUS_H2_LEVEL);
		apart(&made, RUKUS_H2_VEHICLE_NO_LEVEL, RUKUS_H2_LEVEL);
		apart(&made, RUKUS_H2_MACHINE_ANIMATED, RUKUS_H2_MACHINE_ANIMATED);
		apart(&made, RUKUS_H2_MACHINE_ANIMATED, RUKUS_H2_LEVEL);
		only(&made, RUKUS_H2_LEVEL_ONLY, BIT(RUKUS_H2_LEVEL) | BIT(RUKUS_H2_LEVEL_ONLY), layers);
		/* (the level is one fixed body; phantoms see what moves) */
		apart(&made, RUKUS_H2_LEVEL, RUKUS_H2_LEVEL);
		apart(&made, RUKUS_H2_PHANTOM, RUKUS_H2_PHANTOM);
		apart(&made, RUKUS_H2_PHANTOM, RUKUS_H2_LEVEL);
		for (int layer = 0; layer < layers; layer++)
			made.broad[layer] = layer == RUKUS_H2_LEVEL ? 0 : 1;
		made.level_layer = RUKUS_H2_LEVEL;
		made.phantom_layer = RUKUS_H2_PHANTOM;
		made.biped_layer = RUKUS_H2_BIPED;
		made.vehicle_layers = BIT(RUKUS_H2_VEHICLE) | BIT(RUKUS_H2_VEHICLE_NO_LEVEL);
		/* (1.6: masses more than 16 to 1 apart evened out; 1.8: a biped
		against a vehicle moving faster than 1 wu/s) */
		made.mass_ratio = 16.f;
		made.vehicle_throw_speed = 1.f * wu;
		break;
	}
	case RUKUS_TITLE_HALO3:
	{
		/* (halo3-game-physics.md 4.2) */
		const int layers = RUKUS_H3_PHANTOM + 1;
		for (int layer = 0; layer < layers; layer++)
			made.collides[layer] = (1u << layers) - 1u;
		for (int layer : { RUKUS_H3_CRATE_SMALL, RUKUS_H3_CHARACTER, RUKUS_H3_BIPED, RUKUS_H3_VEHICLE, RUKUS_H3_GROUP_20,
				RUKUS_H3_WEAPON })
			apart(&made, RUKUS_H3_CRATE_SMALL, layer);
		for (int layer : { RUKUS_H3_CHARACTER, RUKUS_H3_BIPED, RUKUS_H3_WEAPON })
			apart(&made, RUKUS_H3_CHARACTER, layer);
		only(&made, RUKUS_H3_DEAD,
			BIT(RUKUS_H3_LEVEL) | BIT(RUKUS_H3_CRATE_LARGE) | BIT(RUKUS_H3_MACHINE) | BIT(RUKUS_H3_MACHINE_FLAGGED) |
				BIT(RUKUS_H3_VEHICLE_FLAGGED),
			layers);
		only(&made, RUKUS_H3_JUST_DEAD,
			BIT(RUKUS_H3_LEVEL) | BIT(RUKUS_H3_MACHINE) | BIT(RUKUS_H3_MACHINE_FLAGGED) | BIT(RUKUS_H3_VEHICLE_FLAGGED),
			layers);
		only(&made, RUKUS_H3_RAGDOLL, BIT(RUKUS_H3_LEVEL) | BIT(RUKUS_H3_MACHINE_FLAGGED) | BIT(RUKUS_H3_VEHICLE_FLAGGED),
			layers);
		only(&made, RUKUS_H3_RELAXED_BIPED, BIT(RUKUS_H3_LEVEL), layers);
		for (int machine : { RUKUS_H3_MACHINE, RUKUS_H3_MACHINE_FLAGGED })
			for (int other : { RUKUS_H3_LEVEL, RUKUS_H3_MACHINE, RUKUS_H3_MACHINE_FLAGGED })
				apart(&made, machine, other);
		for (int layer : { RUKUS_H3_WEAPON, RUKUS_H3_BIPED, RUKUS_H3_VEHICLE })
			apart(&made, RUKUS_H3_WEAPON, layer);
		{
			unsigned int mask = BIT(RUKUS_H3_CRATE_MEDIUM) | BIT(RUKUS_H3_VEHICLE) | BIT(RUKUS_H3_VEHICLE_FLAGGED);
			for (int layer = RUKUS_H3_CRATE_LARGE; layer <= RUKUS_H3_MACHINE_FLAGGED; layer++)
				mask |= BIT(layer);
			only(&made, RUKUS_H3_PROJECTILE_VOLUME, mask, layers);
		}
		only(&made, RUKUS_H3_PROXY, BIT(RUKUS_H3_DEBRIS_LARGE), layers);
		only(&made, RUKUS_H3_DEBRIS_SMALL, BIT(RUKUS_H3_DEFAULT), layers);
		only(&made, RUKUS_H3_GROUP_23, BIT(RUKUS_H3_LEVEL) | BIT(RUKUS_H3_GROUP_23) | BIT(RUKUS_H3_VEHICLE_FLAGGED), layers);
		apart(&made, RUKUS_H3_LEVEL, RUKUS_H3_LEVEL);
		apart(&made, RUKUS_H3_PHANTOM, RUKUS_H3_PHANTOM);
		apart(&made, RUKUS_H3_PHANTOM, RUKUS_H3_LEVEL);
		for (int layer = 0; layer < layers; layer++)
			made.broad[layer] = layer == RUKUS_H3_LEVEL ? 0 : 1;
		made.level_layer = RUKUS_H3_LEVEL;
		made.phantom_layer = RUKUS_H3_PHANTOM;
		made.biped_layer = RUKUS_H3_BIPED;
		made.vehicle_layers = BIT(RUKUS_H3_VEHICLE) | BIT(RUKUS_H3_VEHICLE_FLAGGED);
		/* (Halo 3's mass rule and vehicle rule are not on its page: off
		until known) */
		break;
	}
	default:
		return 0;
	}
	*p = made;
	return 1;
}

#undef BIT

void rukus_world_desc_from_profile(struct rukus_world_desc *desc, struct rukus_profile const *profile)
{
	if (!desc || !profile)
		return;
	std::memcpy(desc->collides, profile->collides, sizeof(desc->collides));
	std::memcpy(desc->broad, profile->broad, sizeof(desc->broad));
	desc->gravity[0] = desc->gravity[1] = desc->gravity[2] = 0.f;
	desc->velocity_steps = profile->velocity_steps;
	desc->position_steps = profile->position_steps;
	desc->sleep_velocity = profile->sleep_velocity;
	desc->sleep_time = profile->sleep_time;
	desc->profile = profile;
}

rukus_world *rukus_world_create(struct rukus_world_desc const *desc)
{
	if (!initialized || !desc || desc->max_bodies <= 0)
		return nullptr;
	world_state *w = new world_state(desc->temporary_bytes ? desc->temporary_bytes : 1024 * 1024);

	for (int layer = 0; layer < RUKUS_LAYERS; layer++)
	{
		w->layer_map.broad[layer] = desc->broad[layer] ? 1 : 0;
		w->pair_filter.collides[layer] = desc->collides[layer];
	}
	for (int layer = 0; layer < RUKUS_LAYERS; layer++)
	{
		w->broad_filter.meets[layer] = 0;
		for (int other = 0; other < RUKUS_LAYERS; other++)
		{
			if ((desc->collides[layer] >> other) & 1)
				w->broad_filter.meets[layer] |= (unsigned char)(1u << w->layer_map.broad[other]);
		}
	}
	w->callback = desc->contact;
	w->callback_context = desc->contact_context;
	w->allow = desc->allow;
	w->allow_context = desc->allow_context;
	if (desc->profile)
	{
		w->has_profile = true;
		w->profile = *desc->profile;
	}
	w->contact_listener.world = w;
	w->activation_listener.world = w;
	w->system.Init((uint)desc->max_bodies, 0, desc->max_body_pairs > 0 ? (uint)desc->max_body_pairs : 4096,
		desc->max_contact_constraints > 0 ? (uint)desc->max_contact_constraints : 1024, w->layer_map, w->broad_filter,
		w->pair_filter);
	w->system.SetGravity(vec(desc->gravity));
	w->system.SetContactListener(&w->contact_listener);
	w->system.SetBodyActivationListener(&w->activation_listener);
	{
		PhysicsSettings settings = w->system.GetPhysicsSettings();

		if (desc->velocity_steps > 0)
			settings.mNumVelocitySteps = (uint)desc->velocity_steps;
		if (desc->position_steps > 0)
			settings.mNumPositionSteps = (uint)desc->position_steps;
		if (desc->sleep_velocity > 0.f)
			settings.mPointVelocitySleepThreshold = desc->sleep_velocity;
		if (desc->sleep_time > 0.f)
			settings.mTimeBeforeSleep = desc->sleep_time;
		w->system.SetPhysicsSettings(settings);
		w->sleep_velocity = settings.mPointVelocitySleepThreshold;
		w->sleep_time = settings.mTimeBeforeSleep;
	}
	return (rukus_world *)w;
}

void rukus_world_destroy(rukus_world *world)
{
	world_state *w = state(world);

	if (!w)
		return;
	for (size_t joint = 0; joint < w->joints.size(); joint++)
		joint_drop(w, (int)joint);
	for (Ref<Ragdoll> &rig : w->rigs)
	{
		if (rig)
			rig->RemoveFromPhysicsSystem();
	}
	w->rigs.clear();
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	for (body_slot const &slot : w->bodies)
	{
		if (slot.id.IsInvalid() || slot.rig)
			continue;
		if (slot.added)
			bodies.RemoveBody(slot.id);
		bodies.DestroyBody(slot.id);
	}
	delete w;
}

void rukus_world_step(rukus_world *world, float dt, int collision_steps)
{
	world_state *w = state(world);

	if (!w)
		return;
	w->kept.clear();
	if (w->has_profile)
		profile_caps(w);
	w->stepping = true;
	w->system.Update(dt, collision_steps > 0 ? collision_steps : 1, &w->temporary, &w->jobs);
	pairs_settle(w);
	sleep_settle(w, dt);
	groups_settle(w);
	w->stepping = false;
	/* (the news told: a listener may change the world, and so add news of
	its own, told at once) */
	Array<news> held;
	std::swap(held, w->held);
	for (news const &item : held)
		tell(w, item);
}

void rukus_world_set_collides(rukus_world *world, int layer, unsigned int collides)
{
	world_state *w = state(world);

	if (!w || layer < 0 || layer >= RUKUS_LAYERS)
		return;
	w->pair_filter.collides[layer] = collides;
	/* (the broad phase's masks made again: a layer meeting this one, or this
	one meeting others) */
	for (int one = 0; one < RUKUS_LAYERS; one++)
	{
		w->broad_filter.meets[one] = 0;
		for (int other = 0; other < RUKUS_LAYERS; other++)
		{
			if ((w->pair_filter.collides[one] >> other) & 1)
				w->broad_filter.meets[one] |= (unsigned char)(1u << w->layer_map.broad[other]);
		}
	}
}

void rukus_world_set_listener(rukus_world *world, struct rukus_listener const *listener)
{
	world_state *w = state(world);

	if (!w)
		return;
	if (listener)
		w->listener = *listener;
	else
		w->listener = rukus_listener {};
}

void rukus_world_optimize(rukus_world *world)
{
	if (world)
		state(world)->system.OptimizeBroadPhase();
}

int rukus_world_body_count(rukus_world const *world)
{
	return world ? (int)state(world)->system.GetNumBodies() : 0;
}

int rukus_world_max_bodies(rukus_world const *world)
{
	return world ? (int)state(world)->system.GetMaxBodies() : 0;
}

int rukus_world_active_bodies(rukus_world const *world)
{
	return world ? (int)state(world)->system.GetNumActiveBodies(EBodyType::RigidBody) : 0;
}

float rukus_world_ray(rukus_world *world, float const origin[3], float const direction[3])
{
	struct rukus_hit hit;

	return rukus_world_ray_hit(world, origin, direction, nullptr, &hit) ? hit.fraction : -1.f;
}

/* ---------- bodies */

void rukus_body_desc_init(struct rukus_body_desc *desc)
{
	BodyCreationSettings defaults;

	std::memset(desc, 0, sizeof(*desc));
	desc->rotation[3] = 1.f;
	desc->motion = RUKUS_STATIC;
	desc->friction = defaults.mFriction;
	desc->restitution = defaults.mRestitution;
	desc->linear_damping = defaults.mLinearDamping;
	desc->angular_damping = defaults.mAngularDamping;
	desc->gravity_factor = defaults.mGravityFactor;
	desc->mass_mode = RUKUS_MASS_FROM_SHAPE;
}

int rukus_body_create(rukus_world *world, struct rukus_body_desc const *desc)
{
	world_state *w = state(world);

	if (!w || !desc || !desc->shape)
		return -1;
	EMotionType motion = desc->motion == RUKUS_DYNAMIC ? EMotionType::Dynamic :
		desc->motion == RUKUS_KINEMATIC ? EMotionType::Kinematic : EMotionType::Static;
	BodyCreationSettings body(shape_of(desc->shape), RVec3(vec(desc->position)), quat(desc->rotation), motion,
		(ObjectLayer)desc->layer);

	body.mFriction = desc->friction;
	body.mRestitution = desc->restitution;
	body.mLinearDamping = desc->linear_damping;
	body.mAngularDamping = desc->angular_damping;
	body.mGravityFactor = desc->gravity_factor;
	if (desc->max_linear_velocity > 0.f)
		body.mMaxLinearVelocity = desc->max_linear_velocity;
	if (desc->max_angular_velocity > 0.f)
		body.mMaxAngularVelocity = desc->max_angular_velocity;
	if (desc->flags & RUKUS_BODY_NO_TURNING)
		body.mAllowedDOFs = EAllowedDOFs::TranslationX | EAllowedDOFs::TranslationY | EAllowedDOFs::TranslationZ;
	if (desc->flags & RUKUS_BODY_LINEAR_CAST)
		body.mMotionQuality = EMotionQuality::LinearCast;
	if (desc->flags & RUKUS_BODY_NEVER_SLEEP)
		body.mAllowSleeping = false;
	if (desc->flags & RUKUS_BODY_EDGE_REMOVAL)
		body.mEnhancedInternalEdgeRemoval = true;
	if (desc->flags & RUKUS_BODY_KINEMATIC_MEETS_DYNAMIC_ONLY)
		body.mCollideKinematicVsNonDynamic = false;
	if (desc->velocity_steps > 0)
		body.mNumVelocityStepsOverride = (uint)desc->velocity_steps;
	if (desc->position_steps > 0)
		body.mNumPositionStepsOverride = (uint)desc->position_steps;
	body.mUserData = (uint64)desc->user | ((desc->flags & RUKUS_BODY_SHAPE_MATERIALS) ? SHAPE_MATERIALS : 0);
	/* (its number: the next kept) */
	body.mCollisionGroup = CollisionGroup(w->filter, desc->system_group, (CollisionGroup::SubGroupID)w->bodies.size());
	switch (desc->mass_mode)
	{
	case RUKUS_MASS_GIVEN:
		body.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
		body.mMassPropertiesOverride.mMass = desc->mass;
		break;
	case RUKUS_MASS_AND_INERTIA_GIVEN:
		body.mOverrideMassProperties = EOverrideMassProperties::MassAndInertiaProvided;
		body.mMassPropertiesOverride.mMass = desc->mass;
		body.mMassPropertiesOverride.mInertia = matrix(desc->inertia);
		break;
	default:
		break;
	}
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	BodyID id;
	bool add = !(desc->flags & RUKUS_BODY_START_DISABLED);
	EActivation activation = (desc->flags & RUKUS_BODY_START_ACTIVE) ? EActivation::Activate : EActivation::DontActivate;
	if (add)
		id = bodies.CreateAndAddBody(body, activation);
	else
	{
		Body *made = bodies.CreateBody(body);
		if (made)
			id = made->GetID();
	}
	if (id.IsInvalid())
	{
		log_line("no body (%d of at most %d)", (int)w->system.GetNumBodies(), (int)w->system.GetMaxBodies());
		return -1;
	}
	int number = keep(w, id, add, false, (desc->flags & RUKUS_BODY_KEEP_CONTACTS) != 0);
	if (desc->sleep_scale > 0.f && desc->sleep_scale != 1.f && motion == EMotionType::Dynamic)
		w->watched.push_back(sleep_watch { number, desc->sleep_scale, 0.f });
	return number;
}

void rukus_body_destroy(rukus_world *world, int body)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid() || w->bodies[(size_t)body].rig)
		return;
	joints_drop_of_body(w, body);
	tell_body_removed(w, body, id);
	for (size_t index = 0; index < w->watched.size(); index++)
	{
		if (w->watched[index].body == body)
		{
			w->watched[index] = w->watched.back();
			w->watched.pop_back();
			break;
		}
	}
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	if (w->bodies[(size_t)body].added)
		bodies.RemoveBody(id);
	bodies.DestroyBody(id);
	w->bodies[(size_t)body].id = BodyID();
	w->bodies[(size_t)body].added = false;
}

void rukus_body_set_enabled(rukus_world *world, int body, int enabled)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid() || w->bodies[(size_t)body].rig || (enabled != 0) == w->bodies[(size_t)body].added)
		return;
	if (enabled)
		w->system.GetBodyInterfaceNoLock().AddBody(id, EActivation::DontActivate);
	else
	{
		contacts_forget_body(w, body);
		w->system.GetBodyInterfaceNoLock().RemoveBody(id);
	}
	w->bodies[(size_t)body].added = enabled != 0;
}

int rukus_body_enabled(rukus_world const *world, int body)
{
	world_state const *w = state(world);
	BodyID id = body_id(w, body);

	return !id.IsInvalid() && w->bodies[(size_t)body].added;
}

void rukus_body_get_transform(rukus_world *world, int body, float position[3], float rotation[4])
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
		return;
	RVec3 p;
	Quat q;
	w->system.GetBodyInterfaceNoLock().GetPositionAndRotation(id, p, q);
	position[0] = (float)p.GetX();
	position[1] = (float)p.GetY();
	position[2] = (float)p.GetZ();
	store(q, rotation);
}

void rukus_body_set_transform(rukus_world *world, int body, float const position[3], float const rotation[4],
	int activate)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (!id.IsInvalid())
		w->system.GetBodyInterfaceNoLock().SetPositionAndRotation(id, RVec3(vec(position)), quat(rotation),
			activate ? EActivation::Activate : EActivation::DontActivate);
}

void rukus_body_move_kinematic(rukus_world *world, int body, float const position[3], float const rotation[4],
	float dt, float settle_distance, float settle_rotation)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
		return;
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	RVec3 to(vec(position)), at;
	Quat turn = quat(rotation), was;

	if (settle_distance > 0.f || settle_rotation > 0.f)
	{
		bodies.GetPositionAndRotation(id, at, was);
		if (Vec3(at - to).LengthSq() < settle_distance * settle_distance && was.IsClose(turn, settle_rotation))
		{
			if (bodies.IsActive(id))
				bodies.SetLinearAndAngularVelocity(id, Vec3::sZero(), Vec3::sZero());
			return;
		}
	}
	bodies.MoveKinematic(id, to, turn, dt);
}

void rukus_body_get_velocity(rukus_world *world, int body, float linear[3], float angular[3])
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
		return;
	Vec3 l, a;
	w->system.GetBodyInterfaceNoLock().GetLinearAndAngularVelocity(id, l, a);
	if (linear)
		store(l, linear);
	if (angular)
		store(a, angular);
}

void rukus_body_set_velocity(rukus_world *world, int body, float const linear[3], float const angular[3])
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
		return;
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	if (linear && angular)
		bodies.SetLinearAndAngularVelocity(id, vec(linear), vec(angular));
	else if (linear)
		bodies.SetLinearVelocity(id, vec(linear));
	else if (angular)
		bodies.SetAngularVelocity(id, vec(angular));
}

void rukus_body_point_velocity(rukus_world *world, int body, float const point[3], float velocity[3])
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
	{
		velocity[0] = velocity[1] = velocity[2] = 0.f;
		return;
	}
	store(w->system.GetBodyInterfaceNoLock().GetPointVelocity(id, RVec3(vec(point))), velocity);
}

void rukus_body_add_velocity_at(rukus_world *world, int body, float const change[3], float const point[3])
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
		return;
	BodyLockWrite lock(w->system.GetBodyLockInterfaceNoLock(), id);
	if (!lock.Succeeded() || !lock.GetBody().IsDynamic())
		return;
	Body &b = lock.GetBody();
	float mass = 1.f / b.GetMotionProperties()->GetInverseMass();
	Vec3 impulse = vec(change) * mass;
	if (point)
		b.AddImpulse(impulse, RVec3(vec(point)));
	else
		b.AddImpulse(impulse);
	lock.ReleaseLock();
	w->system.GetBodyInterfaceNoLock().ActivateBody(id);
}

void rukus_body_add_force(rukus_world *world, int body, float const force[3], float const point[3])
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
		return;
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	if (point)
		bodies.AddForce(id, vec(force), RVec3(vec(point)));
	else
		bodies.AddForce(id, vec(force));
}

void rukus_body_add_velocity(rukus_world *world, int body, float const linear[3])
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
		return;
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	bodies.SetLinearVelocity(id, bodies.GetLinearVelocity(id) + vec(linear));
	bodies.ActivateBody(id);
}

void rukus_body_add_impulse(rukus_world *world, int body, float const impulse[3], float const point[3])
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
		return;
	if (point)
		w->system.GetBodyInterfaceNoLock().AddImpulse(id, vec(impulse), RVec3(vec(point)));
	else
		w->system.GetBodyInterfaceNoLock().AddImpulse(id, vec(impulse));
}

void rukus_body_add_angular_impulse(rukus_world *world, int body, float const impulse[3])
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (!id.IsInvalid())
		w->system.GetBodyInterfaceNoLock().AddAngularImpulse(id, vec(impulse));
}

int rukus_body_motion(rukus_world *world, int body)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
		return -1;
	switch (w->system.GetBodyInterfaceNoLock().GetMotionType(id))
	{
	case EMotionType::Dynamic:
		return RUKUS_DYNAMIC;
	case EMotionType::Kinematic:
		return RUKUS_KEYFRAMED;
	default:
		return RUKUS_STATIC;
	}
}

void rukus_body_center_of_mass(rukus_world *world, int body, float center[3])
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
	{
		center[0] = center[1] = center[2] = 0.f;
		return;
	}
	store(Vec3(w->system.GetBodyInterfaceNoLock().GetCenterOfMassPosition(id)), center);
}

void rukus_body_inverse_inertia(rukus_world *world, int body, float inverse[9])
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	std::memset(inverse, 0, 9 * sizeof(float));
	if (id.IsInvalid())
		return;
	BodyLockRead lock(w->system.GetBodyLockInterfaceNoLock(), id);
	if (!lock.Succeeded() || !lock.GetBody().IsDynamic())
		return;
	Mat44 m = lock.GetBody().GetInverseInertia();
	for (int row = 0; row < 3; row++)
		for (int column = 0; column < 3; column++)
			inverse[3 * row + column] = m(row, column);
}

void rukus_body_bounds(rukus_world *world, int body, float low[3], float high[3])
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
	{
		low[0] = low[1] = low[2] = high[0] = high[1] = high[2] = 0.f;
		return;
	}
	AABox box = w->system.GetBodyInterfaceNoLock().GetTransformedShape(id).GetWorldSpaceBounds();
	store(box.mMin, low);
	store(box.mMax, high);
}

unsigned int rukus_body_user(rukus_world *world, int body)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	return id.IsInvalid() ? 0 : (unsigned int)(w->system.GetBodyInterfaceNoLock().GetUserData(id) & USER_MASK);
}

void rukus_body_set_user(rukus_world *world, int body, unsigned int user)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
		return;
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	bodies.SetUserData(id, (bodies.GetUserData(id) & ~USER_MASK) | user);
}

float rukus_body_mass(rukus_world *world, int body)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
		return 0.f;
	BodyLockRead lock(w->system.GetBodyLockInterface(), id);
	if (!lock.Succeeded() || !lock.GetBody().IsDynamic())
		return 0.f;
	return 1.f / lock.GetBody().GetMotionProperties()->GetInverseMass();
}

void rukus_body_activate(rukus_world *world, int body)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (!id.IsInvalid())
		w->system.GetBodyInterfaceNoLock().ActivateBody(id);
}

void rukus_body_deactivate(rukus_world *world, int body)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (!id.IsInvalid())
		w->system.GetBodyInterfaceNoLock().DeactivateBody(id);
}

int rukus_body_active(rukus_world *world, int body)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	return !id.IsInvalid() && w->system.GetBodyInterfaceNoLock().IsActive(id);
}

void rukus_body_drive(rukus_world *world, int body, float const position[3], float const rotation[4], float dt,
	float weight)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid() || !(dt > 0.f) || !(weight > 0.f))
		return;
	weight = std::min(weight, 1.f);
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	RVec3 now;
	Quat turned;
	bodies.GetPositionAndRotation(id, now, turned);
	Vec3 there = vec(position);
	Quat goal = quat(rotation);
	if (there.IsNaN() || goal.IsNaN())
		return;
	/* (the velocity and spin that reach the pose in dt: a kinematic body's,
	as the engine moves one) */
	Vec3 linear = (there - Vec3(now)) / dt;
	Vec3 axis;
	float angle;
	(goal * turned.Conjugated()).Normalized().GetAxisAngle(axis, angle);
	Vec3 angular = axis * (angle / dt);
	Vec3 v = bodies.GetLinearVelocity(id), spin = bodies.GetAngularVelocity(id);
	bodies.SetLinearAndAngularVelocity(id, v + (linear - v) * weight, spin + (angular - spin) * weight);
	bodies.ActivateBody(id);
}

void rukus_body_set_layer(rukus_world *world, int body, int layer)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (!id.IsInvalid() && layer >= 0 && layer < RUKUS_LAYERS)
		w->system.GetBodyInterfaceNoLock().SetObjectLayer(id, (ObjectLayer)layer);
}

int rukus_body_layer(rukus_world *world, int body)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	return id.IsInvalid() ? -1 : (int)w->system.GetBodyInterfaceNoLock().GetObjectLayer(id);
}

void rukus_body_set_system_group(rukus_world *world, int body, unsigned int system_group)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid() || w->bodies[(size_t)body].rig)
		return;
	w->system.GetBodyInterfaceNoLock().SetCollisionGroup(id,
		CollisionGroup(w->filter, system_group & ~RIG_GROUP, (CollisionGroup::SubGroupID)body));
}

void rukus_body_set_sleep_allowed(rukus_world *world, int body, int allowed)
{
	world_state *w = state(world);
	BodyID id = body_id(w, body);

	if (id.IsInvalid())
		return;
	BodyLockWrite lock(w->system.GetBodyLockInterfaceNoLock(), id);
	if (lock.Succeeded())
		lock.GetBody().SetAllowSleeping(allowed != 0);
}

void rukus_body_set_sleep_scale(rukus_world *world, int body, float scale)
{
	world_state *w = state(world);

	if (body_id(w, body).IsInvalid())
		return;
	for (size_t index = 0; index < w->watched.size(); index++)
	{
		if (w->watched[index].body != body)
			continue;
		if (scale > 0.f && scale != 1.f)
			w->watched[index].scale = scale;
		else
		{
			w->watched[index] = w->watched.back();
			w->watched.pop_back();
		}
		return;
	}
	if (scale > 0.f && scale != 1.f)
		w->watched.push_back(sleep_watch { body, scale, 0.f });
}

int rukus_body_group(rukus_world *world, int body)
{
	world_state *w = state(world);

	if (!w || body < 0 || body >= (int)w->group_of.size())
		return -1;
	return w->group_of[(size_t)body];
}

int rukus_world_group_count(rukus_world *world)
{
	world_state *w = state(world);

	return w && !w->group_first.empty() ? (int)w->group_first.size() - 1 : 0;
}

int rukus_world_group_bodies(rukus_world *world, int group, int *bodies, int most)
{
	world_state *w = state(world);

	if (!w || group < 0 || group + 1 >= (int)w->group_first.size())
		return 0;
	int first = w->group_first[(size_t)group], count = w->group_first[(size_t)group + 1] - first;
	for (int index = 0; index < count && index < most && bodies; index++)
		bodies[index] = w->group_bodies[(size_t)(first + index)];
	return count;
}

void rukus_phantom_desc_init(struct rukus_phantom_desc *desc)
{
	std::memset(desc, 0, sizeof(*desc));
	desc->rotation[3] = 1.f;
}

int rukus_phantom_create(rukus_world *world, struct rukus_phantom_desc const *desc)
{
	world_state *w = state(world);

	if (!w || !desc)
		return -1;
	RefConst<Shape> shape;
	Vec3 at = vec(desc->position);
	if (desc->shape)
		shape = shape_of(desc->shape);
	else
	{
		/* (the box low..high: its middle moved out, in the phantom's frame) */
		Vec3 low = vec(desc->low), high = vec(desc->high), half = 0.5f * (high - low);
		if (!(half.GetX() > 0.f && half.GetY() > 0.f && half.GetZ() > 0.f))
			return -1;
		Ref<Shape> box = new BoxShape(half, 0.f);
		Vec3 middle = 0.5f * (low + high);
		if (middle.IsNearZero())
			shape = box;
		else
		{
			Shape::ShapeResult moved = RotatedTranslatedShapeSettings(middle, Quat::sIdentity(), box).Create();
			if (moved.HasError())
				return -1;
			shape = moved.Get();
		}
	}
	BodyCreationSettings body(shape, RVec3(at), quat(desc->rotation), EMotionType::Kinematic, (ObjectLayer)desc->layer);
	body.mIsSensor = true;
	body.mAllowSleeping = false;
	body.mUserData = (uint64)desc->user;
	body.mCollisionGroup = CollisionGroup(w->filter, desc->system_group, (CollisionGroup::SubGroupID)w->bodies.size());
	BodyID id = w->system.GetBodyInterfaceNoLock().CreateAndAddBody(body, EActivation::Activate);
	if (id.IsInvalid())
	{
		log_line("no phantom (%d of at most %d)", (int)w->system.GetNumBodies(), (int)w->system.GetMaxBodies());
		return -1;
	}
	int number = keep(w, id, true, false, false);
	w->bodies[(size_t)number].phantom = true;
	return number;
}

int rukus_body_is_phantom(rukus_world const *world, int body)
{
	world_state const *w = state(world);

	return !body_id(w, body).IsInvalid() && w->bodies[(size_t)body].phantom ? 1 : 0;
}

int rukus_phantom_overlaps(rukus_world *world, int phantom, int *bodies, int most)
{
	world_state *w = state(world);
	int count = 0;

	if (!w)
		return 0;
	for (uint64 key : w->inside_order)
	{
		if ((int)(uint32)(key >> 32) != phantom)
			continue;
		if (bodies && count < most)
			bodies[count] = (int)(uint32)key;
		count++;
	}
	return count;
}

void rukus_query_filter_init(struct rukus_query_filter *filter)
{
	std::memset(filter, 0, sizeof(*filter));
	filter->ignore_body = -1;
}

int rukus_world_ray_hit(rukus_world *world, float const origin[3], float const direction[3],
	struct rukus_query_filter const *filter, struct rukus_hit *hit)
{
	world_state *w = state(world);

	if (!w || !hit)
		return 0;
	query q(w, filter);
	RRayCast ray { RVec3(vec(origin)), vec(direction) };
	RayCastResult found;
	if (!w->system.GetNarrowPhaseQuery().CastRay(ray, found, {}, q.layers, q.bodies))
		return 0;
	hit_of(w, found.mBodyID, found.mSubShapeID2, ray.GetPointOnRay(found.mFraction), Vec3::sZero(), true,
		found.mFraction, hit);
	return 1;
}

int rukus_world_cast(rukus_world *world, rukus_shape const *shape, float const position[3], float const rotation[4],
	float const direction[3], struct rukus_query_filter const *filter, struct rukus_hit *hit)
{
	world_state *w = state(world);

	if (!w || !shape || !hit)
		return 0;
	query q(w, filter);
	RShapeCast cast = RShapeCast::sFromWorldTransform(shape_of(shape), Vec3::sOne(),
		RMat44::sRotationTranslation(quat(rotation), RVec3(vec(position))), vec(direction));
	ShapeCastSettings settings;
	settings.mBackFaceModeTriangles = EBackFaceMode::CollideWithBackFaces;
	ClosestHitCollisionCollector<CastShapeCollector> collector;
	w->system.GetNarrowPhaseQuery().CastShape(cast, settings, RVec3::sZero(), collector, {}, q.layers, q.bodies);
	if (!collector.HadHit())
		return 0;
	ShapeCastResult const &found = collector.mHit;
	/* (the axis points into what was hit: the normal out of it is its
	reverse) */
	hit_of(w, found.mBodyID2, found.mSubShapeID2, RVec3(found.mContactPointOn2), -found.mPenetrationAxis, false,
		found.mFraction, hit);
	return 1;
}

int rukus_world_overlap(rukus_world *world, rukus_shape const *shape, float const position[3], float const rotation[4],
	struct rukus_query_filter const *filter, int *bodies, int most)
{
	world_state *w = state(world);

	if (!w || !shape)
		return 0;
	query q(w, filter);
	CollideShapeSettings settings;
	settings.mBackFaceMode = EBackFaceMode::CollideWithBackFaces;
	AllHitCollisionCollector<CollideShapeCollector> collector;
	RMat44 at = RMat44::sRotationTranslation(quat(rotation), RVec3(vec(position)));
	/* (the shape's frame is its origin; the engine wants its centre of
	mass) */
	at = at.PreTranslated(shape_of(shape)->GetCenterOfMass());
	w->system.GetNarrowPhaseQuery().CollideShape(shape_of(shape), Vec3::sOne(), at, settings, RVec3::sZero(), collector,
		{}, q.layers, q.bodies);
	Array<int> seen;
	for (CollideShapeResult const &found : collector.mHits)
	{
		int number = number_of(w, found.mBodyID2);
		if (number >= 0 && std::find(seen.begin(), seen.end(), number) == seen.end())
			seen.push_back(number);
	}
	std::sort(seen.begin(), seen.end());
	for (size_t index = 0; index < seen.size() && (int)index < most && bodies; index++)
		bodies[index] = seen[index];
	return (int)seen.size();
}

int rukus_world_bodies_in_box(rukus_world *world, float const low[3], float const high[3],
	struct rukus_query_filter const *filter, int *bodies, int most, int wake)
{
	world_state *w = state(world);

	if (!w)
		return 0;
	query q(w, filter);
	AllHitCollisionCollector<CollideShapeBodyCollector> collector;
	w->system.GetBroadPhaseQuery().CollideAABox(AABox(vec(low), vec(high)), collector, {}, q.layers);
	BodyLockInterfaceNoLock const &locks = w->system.GetBodyLockInterfaceNoLock();
	Array<int> seen;
	Array<BodyID> to_wake;
	for (BodyID id : collector.mHits)
	{
		if (!q.bodies.ShouldCollide(id))
			continue;
		BodyLockRead lock(locks, id);
		if (!lock.Succeeded() || !q.bodies.ShouldCollideLocked(lock.GetBody()))
			continue;
		int number = number_of(w, id);
		if (number < 0)
			continue;
		seen.push_back(number);
		if (wake && lock.GetBody().IsDynamic())
			to_wake.push_back(id);
	}
	BodyInterface &all = w->system.GetBodyInterfaceNoLock();
	for (BodyID id : to_wake)
		all.ActivateBody(id);
	std::sort(seen.begin(), seen.end());
	for (size_t index = 0; index < seen.size() && (int)index < most && bodies; index++)
		bodies[index] = seen[index];
	return (int)seen.size();
}

float rukus_body_closest(rukus_world *world, int body_a, int body_b, float most, float point_a[3], float point_b[3])
{
	world_state *w = state(world);
	BodyID a = body_id(w, body_a), b = body_id(w, body_b);

	if (a.IsInvalid() || b.IsInvalid() || a == b)
		return most + 1.f;
	TransformedShape shape_a = w->system.GetBodyInterfaceNoLock().GetTransformedShape(a);
	CollideShapeSettings settings;
	settings.mMaxSeparationDistance = std::max(0.f, most);
	settings.mBackFaceMode = EBackFaceMode::CollideWithBackFaces;
	ClosestHitCollisionCollector<CollideShapeCollector> collector;
	only_body only_b;
	only_b.body = b;
	w->system.GetNarrowPhaseQuery().CollideShape(shape_a.mShape, shape_a.GetShapeScale(),
		shape_a.GetCenterOfMassTransform(), settings, RVec3::sZero(), collector, {}, {}, only_b);
	if (!collector.HadHit())
		return most + 1.f;
	CollideShapeResult const &found = collector.mHit;
	if (point_a)
		store(Vec3(found.mContactPointOn1), point_a);
	if (point_b)
		store(Vec3(found.mContactPointOn2), point_b);
	return -found.mPenetrationDepth;
}

int rukus_body_contacts(rukus_world *world, int body, struct rukus_body_contact *contacts, int most)
{
	world_state *w = state(world);
	int count = 0;

	if (!w)
		return 0;
	for (kept_contact const &item : w->kept)
	{
		if (item.body != body)
			continue;
		if (contacts && count < most)
			contacts[count] = item.contact;
		count++;
	}
	return count;
}

/* ---------- ragdoll rigs */

int rukus_rig_create(rukus_world *world, struct rukus_rig_desc const *desc)
{
	world_state *w = state(world);

	if (!w || !desc || !desc->parts || desc->count <= 0)
		return -1;
	struct rukus_rig_part const *in = desc->parts;
	int count = desc->count;
	Ref<Skeleton> skeleton = new Skeleton;
	Ref<RagdollSettings> settings = new RagdollSettings;
	char name[16];

	for (int part = 0; part < count; part++)
	{
		if (in[part].parent >= part || !in[part].shape)
			return -1;
		snprintf(name, sizeof(name), "p%d", part);
		skeleton->AddJoint(name, in[part].parent);
	}
	settings->mSkeleton = skeleton;
	settings->mParts.resize((size_t)count);
	for (int index = 0; index < count; index++)
	{
		struct rukus_rig_part const *b = &in[index];
		RagdollSettings::Part &part = settings->mParts[(size_t)index];

		part.SetShape(shape_of(b->shape));
		part.mPosition = RVec3(vec(b->position));
		part.mRotation = quat(b->rotation);
		part.mMotionType = EMotionType::Dynamic;
		part.mObjectLayer = (ObjectLayer)b->layer;
		part.mFriction = b->friction;
		part.mRestitution = b->restitution;
		part.mLinearDamping = b->linear_damping;
		part.mAngularDamping = b->angular_damping;
		if (b->max_linear_velocity > 0.f)
			part.mMaxLinearVelocity = b->max_linear_velocity;
		part.mMotionQuality = (b->flags & RUKUS_BODY_LINEAR_CAST) ? EMotionQuality::LinearCast : EMotionQuality::Discrete;
		if (b->flags & RUKUS_BODY_EDGE_REMOVAL)
			part.mEnhancedInternalEdgeRemoval = true;
		if (desc->velocity_steps > 0)
			part.mNumVelocityStepsOverride = (uint)desc->velocity_steps;
		if (desc->position_steps > 0)
			part.mNumPositionStepsOverride = (uint)desc->position_steps;
		if (b->mass > 0.f)
		{
			part.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
			part.mMassPropertiesOverride.mMass = b->mass;
		}
		else
			part.mOverrideMassProperties = EOverrideMassProperties::CalculateMassAndInertia;
		if (b->parent < 0 || b->joint == RUKUS_JOINT_NONE)
			continue;
		Quat turn_parent = quat(in[b->parent].rotation), turn = quat(b->rotation);
		Vec3 pivot = vec(b->position);
		uint velocity_steps = (uint)std::max(0, desc->velocity_steps);
		uint position_steps = (uint)std::max(0, desc->position_steps);
		if (b->joint == RUKUS_JOINT_HINGE)
		{
			Ref<HingeConstraintSettings> hinge = new HingeConstraintSettings;
			Vec3 axis1 = (turn_parent * vec(&b->parent_axes[0])).Normalized();
			Vec3 axis2 = (turn * vec(&b->axes[0])).Normalized();
			Vec3 normal1 = turn_parent * vec(&b->parent_axes[3]);
			Vec3 normal2 = turn * vec(&b->axes[3]);

			normal1 = (normal1 - axis1 * axis1.Dot(normal1)).Normalized();
			normal2 = (normal2 - axis2 * axis2.Dot(normal2)).Normalized();
			hinge->mPoint1 = hinge->mPoint2 = RVec3(pivot);
			hinge->mHingeAxis1 = axis1;
			hinge->mHingeAxis2 = axis2;
			hinge->mNormalAxis1 = normal1;
			hinge->mNormalAxis2 = normal2;
			hinge->mLimitsMin = b->limits[0];
			hinge->mLimitsMax = b->limits[1];
			hinge->mMaxFrictionTorque = b->joint_friction;
			hinge->mNumVelocityStepsOverride = velocity_steps;
			hinge->mNumPositionStepsOverride = position_steps;
			part.mToParent = hinge;
		}
		else
		{
			Ref<SixDOFConstraintSettings> joint = new SixDOFConstraintSettings;
			Vec3 x1 = (turn_parent * vec(&b->parent_axes[0])).Normalized();
			Vec3 x2 = (turn * vec(&b->axes[0])).Normalized();
			Vec3 y1 = turn_parent * vec(&b->parent_axes[3]);
			Vec3 y2 = turn * vec(&b->axes[3]);

			y1 = (y1 - x1 * x1.Dot(y1)).Normalized();
			y2 = (y2 - x2 * x2.Dot(y2)).Normalized();
			joint->mNumVelocityStepsOverride = velocity_steps;
			joint->mNumPositionStepsOverride = position_steps;
			joint->mPosition1 = joint->mPosition2 = RVec3(pivot);
			joint->mAxisX1 = x1;
			joint->mAxisY1 = y1;
			joint->mAxisX2 = x2;
			joint->mAxisY2 = y2;
			joint->mSwingType = ESwingType::Pyramid;
			joint->MakeFixedAxis(SixDOFConstraintSettings::TranslationX);
			joint->MakeFixedAxis(SixDOFConstraintSettings::TranslationY);
			joint->MakeFixedAxis(SixDOFConstraintSettings::TranslationZ);
			for (int axis = 0; axis < 3; axis++)
			{
				SixDOFConstraintSettings::EAxis which =
					(SixDOFConstraintSettings::EAxis)(SixDOFConstraintSettings::RotationX + axis);
				joint->SetLimitedAxis(which, b->limits[2 * axis], b->limits[2 * axis + 1]);
				joint->mMaxFriction[which] = b->joint_friction;
			}
			part.mToParent = joint;
		}
	}
	/* (the masses and inertia made steady for the joints: Jolt's) */
	settings->Stabilize();
	{
		Array<Mat44> joints((size_t)count);
		for (int part = 0; part < count; part++)
			joints[(size_t)part] = Mat44::sRotationTranslation(quat(in[part].rotation), vec(in[part].position));
		/* (parts joined, or overlapping at the start, never meet) */
		settings->DisableParentChildCollisions(joints.data(), 0.f);
		if (desc->no_collision_joints > 1)
		{
			GroupFilterTable *table = const_cast<GroupFilterTable *>(
				static_cast<GroupFilterTable const *>(settings->mParts[0].mCollisionGroup.GetGroupFilter()));
			if (table)
			{
				for (int a = 0; a < count; a++)
					for (int b = a + 1; b < count; b++)
					{
						if (tree_distance(in, a, b, desc->no_collision_joints) <= desc->no_collision_joints)
							table->DisableCollision(a, b);
					}
			}
		}
	}
	settings->CalculateBodyIndexToConstraintIndex();
	settings->CalculateConstraintIndexToBodyIdxPair();
	size_t slot = 0;
	while (slot < w->rigs.size() && w->rigs[slot])
		slot++;
	Ref<Ragdoll> ragdoll = settings->CreateRagdoll(0, 0, &w->system);
	if (!ragdoll)
		return -1;
	if (slot == w->rigs.size())
	{
		w->rigs.push_back(nullptr);
		w->rig_bodies.emplace_back();
	}
	/* (the parts in the world's filter, under the rig's slot, by the table
	of which parts meet) */
	if (w->filter->rigs.size() <= slot)
		w->filter->rigs.resize(slot + 1);
	w->filter->rigs[slot].table =
		static_cast<GroupFilterTable const *>(settings->mParts[0].mCollisionGroup.GetGroupFilter());
	w->filter->rigs[slot].system_group = desc->system_group;
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	for (int part = 0; part < count; part++)
		bodies.SetCollisionGroup(ragdoll->GetBodyID(part),
			CollisionGroup(w->filter, RIG_GROUP | (CollisionGroup::GroupID)slot, (CollisionGroup::SubGroupID)part));
	ragdoll->AddToPhysicsSystem(EActivation::Activate);
	Array<int> numbers;
	for (int part = 0; part < count; part++)
	{
		BodyID id = ragdoll->GetBodyID(part);
		bodies.SetLinearAndAngularVelocity(id, vec(in[part].velocity), vec(in[part].angular_velocity));
		numbers.push_back(keep(w, id, true, true, (in[part].flags & RUKUS_BODY_KEEP_CONTACTS) != 0));
	}
	w->rigs[slot] = ragdoll;
	w->rig_bodies[slot] = std::move(numbers);
	return (int)slot;
}

void rukus_rig_destroy(rukus_world *world, int rig)
{
	world_state *w = state(world);
	Ragdoll *r = rig_of(w, rig);

	if (!r)
		return;
	for (int number : w->rig_bodies[(size_t)rig])
	{
		joints_drop_of_body(w, number);
		tell_body_removed(w, number, w->bodies[(size_t)number].id);
	}
	r->RemoveFromPhysicsSystem();
	for (int number : w->rig_bodies[(size_t)rig])
	{
		w->bodies[(size_t)number].id = BodyID();
		w->bodies[(size_t)number].added = false;
	}
	w->rig_bodies[(size_t)rig].clear();
	w->rigs[(size_t)rig] = nullptr;
	w->filter->rigs[(size_t)rig] = world_filter::rig();
}

int rukus_rig_part_count(rukus_world const *world, int rig)
{
	Ragdoll *r = rig_of(state(world), rig);

	return r ? (int)r->GetBodyCount() : 0;
}

int rukus_rig_body(rukus_world const *world, int rig, int part)
{
	world_state const *w = state(world);
	Ragdoll *r = rig_of(w, rig);

	if (!r || part < 0 || part >= (int)w->rig_bodies[(size_t)rig].size())
		return -1;
	return w->rig_bodies[(size_t)rig][(size_t)part];
}

int rukus_rig_active(rukus_world *world, int rig)
{
	Ragdoll *r = rig_of(state(world), rig);

	return r && r->IsActive();
}

void rukus_rig_set_active(rukus_world *world, int rig, int active)
{
	world_state *w = state(world);
	Ragdoll *r = rig_of(w, rig);

	if (!r)
		return;
	if (active)
		r->Activate();
	else
	{
		BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
		for (BodyID id : r->GetBodyIDs())
			bodies.DeactivateBody(id);
	}
}

/* ---------- joints */

void rukus_joint_desc_init(struct rukus_joint_desc *desc)
{
	if (!desc)
		return;
	memset(desc, 0, sizeof(*desc));
	desc->kind = RUKUS_JOINT_BALL;
	desc->body_a = desc->body_b = -1;
	desc->axis_a[0] = desc->axis_b[0] = 1.f;
	desc->normal_a[1] = desc->normal_b[1] = 1.f;
}

int rukus_joint_create(rukus_world *world, struct rukus_joint_desc const *desc)
{
	world_state *w = state(world);

	if (!w || !desc)
		return -1;
	BodyID id_a = body_id(w, desc->body_a), id_b = body_id(w, desc->body_b);
	if (id_a.IsInvalid() || (desc->body_b >= 0 && id_b.IsInvalid()) || desc->body_a == desc->body_b)
	{
		log_line("joint: no such body (%d, %d)", desc->body_a, desc->body_b);
		return -1;
	}
	const BodyLockInterface &lock = w->system.GetBodyLockInterfaceNoLock();
	Body *a = lock.TryGetBody(id_a);
	Body *b = desc->body_b >= 0 ? lock.TryGetBody(id_b) : &Body::sFixedToWorld;
	if (!a || !b)
		return -1;
	/* (each side in the world as the bodies are now) */
	Quat turn_a = a->GetRotation(), turn_b = desc->body_b >= 0 ? b->GetRotation() : Quat::sIdentity();
	RVec3 from_a = a->GetPosition(), from_b = desc->body_b >= 0 ? b->GetPosition() : RVec3::sZero();
	RVec3 pivot_a = from_a + turn_a * vec(desc->pivot_a), pivot_b = from_b + turn_b * vec(desc->pivot_b);
	Vec3 axis_a = turn_a * vec(desc->axis_a), axis_b = turn_b * vec(desc->axis_b);
	Vec3 given_normal_b = turn_b * vec(desc->normal_b);
	/* (pinned: the world's side where a's is now) */
	if (desc->pin && desc->body_b < 0)
	{
		pivot_b = pivot_a;
		axis_b = axis_a;
		given_normal_b = turn_a * vec(desc->normal_a);
	}
	if (axis_a.LengthSq() < 1.0e-12f || axis_b.LengthSq() < 1.0e-12f)
	{
		log_line("joint: an axis of no length");
		return -1;
	}
	axis_a = axis_a.Normalized();
	axis_b = axis_b.Normalized();
	Vec3 normal_a = square_to(axis_a, turn_a * vec(desc->normal_a));
	Vec3 normal_b = square_to(axis_b, given_normal_b);
	uint velocity_steps = (uint)std::max(0, desc->velocity_steps);
	uint position_steps = (uint)std::max(0, desc->position_steps);
	Ref<TwoBodyConstraintSettings> made;
	/* (a limited hinge is a hinge, limited; a ragdoll's joint a swing-twist
	of the limits its tag's angles give) */
	int kind = desc->kind;
	bool limited = desc->limited != 0;
	float limits[6];
	std::memcpy(limits, desc->limits, sizeof(limits));
	if (kind == RUKUS_JOINT_LIMITED_HINGE)
	{
		kind = RUKUS_JOINT_HINGE;
		limited = true;
	}
	else if (kind == RUKUS_JOINT_RAGDOLL)
	{
		float cone = std::max(0.f, desc->limits[2]);
		kind = RUKUS_JOINT_SWING_TWIST;
		limits[0] = desc->limits[0];
		limits[1] = desc->limits[1];
		limits[2] = -cone;
		limits[3] = cone;
		limits[4] = std::max(-cone, std::min(desc->limits[3], desc->limits[4]));
		limits[5] = std::min(cone, std::max(desc->limits[3], desc->limits[4]));
	}

	switch (kind)
	{
	case RUKUS_JOINT_HINGE:
	{
		Ref<HingeConstraintSettings> hinge = new HingeConstraintSettings;

		hinge->mPoint1 = pivot_a;
		hinge->mPoint2 = pivot_b;
		hinge->mHingeAxis1 = axis_a;
		hinge->mHingeAxis2 = axis_b;
		hinge->mNormalAxis1 = normal_a;
		hinge->mNormalAxis2 = normal_b;
		if (limited)
		{
			hinge->mLimitsMin = std::min(limits[0], 0.f);
			hinge->mLimitsMax = std::max(limits[1], 0.f);
		}
		hinge->mMaxFrictionTorque = desc->friction;
		made = hinge;
		break;
	}
	case RUKUS_JOINT_SWING_TWIST:
	{
		Ref<SixDOFConstraintSettings> joint = new SixDOFConstraintSettings;

		joint->mPosition1 = pivot_a;
		joint->mPosition2 = pivot_b;
		joint->mAxisX1 = axis_a;
		joint->mAxisY1 = normal_a;
		joint->mAxisX2 = axis_b;
		joint->mAxisY2 = normal_b;
		joint->mSwingType = ESwingType::Pyramid;
		joint->MakeFixedAxis(SixDOFConstraintSettings::TranslationX);
		joint->MakeFixedAxis(SixDOFConstraintSettings::TranslationY);
		joint->MakeFixedAxis(SixDOFConstraintSettings::TranslationZ);
		for (int axis = 0; axis < 3; axis++)
		{
			SixDOFConstraintSettings::EAxis which =
				(SixDOFConstraintSettings::EAxis)(SixDOFConstraintSettings::RotationX + axis);
			joint->SetLimitedAxis(which, limits[2 * axis], limits[2 * axis + 1]);
			joint->mMaxFriction[which] = desc->friction;
		}
		made = joint;
		break;
	}
	case RUKUS_JOINT_BALL:
	{
		Ref<PointConstraintSettings> ball = new PointConstraintSettings;

		ball->mPoint1 = pivot_a;
		ball->mPoint2 = pivot_b;
		made = ball;
		break;
	}
	case RUKUS_JOINT_SPRING:
	{
		Ref<DistanceConstraintSettings> spring = new DistanceConstraintSettings;

		spring->mPoint1 = pivot_a;
		spring->mPoint2 = pivot_b;
		spring->mMinDistance = std::max(0.f, std::min(desc->limits[0], desc->limits[1]));
		spring->mMaxDistance = std::max(0.f, std::max(desc->limits[0], desc->limits[1]));
		if (desc->frequency > 0.f)
		{
			spring->mLimitsSpringSettings.mMode = ESpringMode::FrequencyAndDamping;
			spring->mLimitsSpringSettings.mFrequency = desc->frequency;
			spring->mLimitsSpringSettings.mDamping = desc->damping;
		}
		made = spring;
		break;
	}
	case RUKUS_JOINT_SLIDER:
	{
		Ref<SliderConstraintSettings> slider = new SliderConstraintSettings;

		slider->mAutoDetectPoint = false;
		slider->mPoint1 = pivot_a;
		slider->mPoint2 = pivot_b;
		slider->mSliderAxis1 = axis_a;
		slider->mSliderAxis2 = axis_b;
		slider->mNormalAxis1 = normal_a;
		slider->mNormalAxis2 = normal_b;
		if (desc->limited)
		{
			slider->mLimitsMin = std::min(desc->limits[0], 0.f);
			slider->mLimitsMax = std::max(desc->limits[1], 0.f);
		}
		slider->mMaxFrictionForce = desc->friction;
		made = slider;
		break;
	}
	default:
		log_line("joint: no kind %d", desc->kind);
		return -1;
	}
	/* (each settings' space is the world's, Jolt's default) */
	made->mNumVelocityStepsOverride = velocity_steps;
	made->mNumPositionStepsOverride = position_steps;

	joint_slot slot;
	slot.constraint = made->Create(*a, *b);
	if (!slot.constraint)
		return -1;
	slot.kind = desc->kind;
	std::memcpy(slot.limits, limits, sizeof(limits));
	slot.limited = limited;
	slot.friction = desc->friction;
	slot.body_a = desc->body_a;
	slot.body_b = desc->body_b;
	slot.added = true;
	/* (the two kept apart, outside a rig; a rig's part meets as it did) */
	if (!desc->collide && desc->body_b >= 0 && !w->bodies[(size_t)desc->body_a].rig && !w->bodies[(size_t)desc->body_b].rig)
	{
		w->filter->pairs.push_back(world_filter::key((uint32)desc->body_a, (uint32)desc->body_b));
		slot.apart = true;
	}
	w->system.AddConstraint(slot.constraint);
	BodyInterface &bodies = w->system.GetBodyInterfaceNoLock();
	if (w->bodies[(size_t)desc->body_a].added && a->IsDynamic())
		bodies.ActivateBody(id_a);
	if (desc->body_b >= 0 && w->bodies[(size_t)desc->body_b].added && b->IsDynamic())
		bodies.ActivateBody(id_b);
	for (size_t index = 0; index < w->joints.size(); index++)
	{
		if (!w->joints[index].constraint)
		{
			w->joints[index] = slot;
			return (int)index;
		}
	}
	w->joints.push_back(slot);
	return (int)w->joints.size() - 1;
}

void rukus_joint_destroy(rukus_world *world, int joint)
{
	world_state *w = state(world);

	if (!w || joint < 0 || joint >= (int)w->joints.size())
		return;
	joint_drop(w, joint);
}

void rukus_joint_set_enabled(rukus_world *world, int joint, int enabled)
{
	world_state *w = state(world);

	if (!w || joint < 0 || joint >= (int)w->joints.size() || !w->joints[(size_t)joint].constraint)
		return;
	w->joints[(size_t)joint].constraint->SetEnabled(enabled != 0);
}

int rukus_joint_enabled(rukus_world const *world, int joint)
{
	world_state const *w = state(world);

	if (!w || joint < 0 || joint >= (int)w->joints.size() || !w->joints[(size_t)joint].constraint)
		return 0;
	return w->joints[(size_t)joint].constraint->GetEnabled() ? 1 : 0;
}

float rukus_joint_position(rukus_world const *world, int joint)
{
	world_state const *w = state(world);

	if (!w || joint < 0 || joint >= (int)w->joints.size() || !w->joints[(size_t)joint].constraint)
		return 0.f;
	joint_slot const &slot = w->joints[(size_t)joint];
	if (slot.kind == RUKUS_JOINT_HINGE || slot.kind == RUKUS_JOINT_LIMITED_HINGE)
		return static_cast<HingeConstraint const *>(slot.constraint.GetPtr())->GetCurrentAngle();
	if (slot.kind == RUKUS_JOINT_SLIDER)
		return static_cast<SliderConstraint const *>(slot.constraint.GetPtr())->GetCurrentPosition();
	return 0.f;
}

static joint_slot const *joint_of(world_state const *w, int joint)
{
	if (!w || joint < 0 || joint >= (int)w->joints.size() || !w->joints[(size_t)joint].constraint)
		return nullptr;
	return &w->joints[(size_t)joint];
}

int rukus_joint_kind(rukus_world const *world, int joint)
{
	joint_slot const *slot = joint_of(state(world), joint);

	return slot ? slot->kind : RUKUS_JOINT_NONE;
}

void rukus_joint_bodies(rukus_world const *world, int joint, int *body_a, int *body_b)
{
	joint_slot const *slot = joint_of(state(world), joint);

	if (body_a)
		*body_a = slot ? slot->body_a : -1;
	if (body_b)
		*body_b = slot ? slot->body_b : -1;
}

void rukus_joint_pivots(rukus_world *world, int joint, float pivot_a[3], float pivot_b[3])
{
	joint_slot const *slot = joint_of(state(world), joint);

	if (!slot)
	{
		std::memset(pivot_a, 0, 3 * sizeof(float));
		std::memset(pivot_b, 0, 3 * sizeof(float));
		return;
	}
	TwoBodyConstraint const *c = slot->constraint.GetPtr();
	RMat44 on_a = c->GetBody1()->GetCenterOfMassTransform() * c->GetConstraintToBody1Matrix();
	RMat44 on_b = c->GetBody2()->GetCenterOfMassTransform() * c->GetConstraintToBody2Matrix();
	store(Vec3(on_a.GetTranslation()), pivot_a);
	store(Vec3(on_b.GetTranslation()), pivot_b);
}

void rukus_joint_scale(rukus_world *world, int joint, float limit_scale, float friction_scale)
{
	joint_slot const *slot = joint_of(state(world), joint);

	if (!slot)
		return;
	auto angle = [&](float a) { return std::max(-JPH_PI, std::min(JPH_PI, a * limit_scale)); };
	float friction = slot->friction * friction_scale;
	switch (slot->kind)
	{
	case RUKUS_JOINT_HINGE:
	case RUKUS_JOINT_LIMITED_HINGE:
	{
		HingeConstraint *hinge = static_cast<HingeConstraint *>(slot->constraint.GetPtr());
		if (slot->limited)
			hinge->SetLimits(std::min(0.f, angle(slot->limits[0])), std::max(0.f, angle(slot->limits[1])));
		hinge->SetMaxFrictionTorque(friction);
		break;
	}
	case RUKUS_JOINT_SWING_TWIST:
	case RUKUS_JOINT_RAGDOLL:
	{
		SixDOFConstraint *joint = static_cast<SixDOFConstraint *>(slot->constraint.GetPtr());
		joint->SetRotationLimits(Vec3(angle(slot->limits[0]), angle(slot->limits[2]), angle(slot->limits[4])),
			Vec3(angle(slot->limits[1]), angle(slot->limits[3]), angle(slot->limits[5])));
		for (int axis = 0; axis < 3; axis++)
			joint->SetMaxFriction((SixDOFConstraintSettings::EAxis)(SixDOFConstraintSettings::RotationX + axis), friction);
		break;
	}
	case RUKUS_JOINT_SLIDER:
		static_cast<SliderConstraint *>(slot->constraint.GetPtr())->SetMaxFrictionForce(friction);
		break;
	default:
		break;
	}
	BodyInterface &bodies = state(world)->system.GetBodyInterfaceNoLock();
	BodyID a = body_id(state(world), slot->body_a);
	if (!a.IsInvalid())
		bodies.ActivateBody(a);
}

}
