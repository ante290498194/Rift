#pragma once

#include <cstdint>
#include <mutex>
#include <string>

namespace af {

// Roblox offsets used by the macro, cross-checked against all dumps in offsets/.
struct Offsets {
    uint64_t fake_data_model_ptr = 0x940D350; // offsets.txt / offsets (2).h : FakeDataModel::Pointer
    uint64_t real_data_model = 0x1F8;         // FakeDataModel::RealDataModel / FakeDataModelToRealDataModel
    uint64_t workspace = 0x168;               // DataModel::Workspace
    uint64_t current_camera = 0x4D0;          // Workspace::CurrentCamera / Workspace::Camera
    uint64_t world = 0x430;                   // DataModel::World / Workspace::World
    uint64_t children_start = 0x70;           // Instance::ChildrenStart / Children
    uint64_t children_end = 0x8;              // Instance::ChildrenEnd / ChildrenSize
    uint64_t name_container = 0x68;           // Instance::NameContainer / NameHolder
    uint64_t name = 0x0;                      // Instance::Name
    uint64_t class_descriptor = 0x18;         // Instance::ClassDescriptor
    uint64_t class_name = 0x8;                // Instance::ClassName / ClassDescriptorToClassName
    uint64_t local_player = 0x118;            // Players::LocalPlayer / Player::LocalPlayer
    uint64_t model_instance = 0x2D0;          // Player::ModelInstance
    uint64_t primitive = 0x178;               // BasePart::Primitive / Primitive::Pointer
    uint64_t primitive_position = 0xD4;       // Primitive::Position
    uint64_t primitive_rotation = 0xB0;       // Primitive::CFrame
    uint64_t primitive_velocity = 0xE0;       // Primitive::Velocity
    uint64_t primitive_size = 0x1C4;          // Primitive::Size
    uint64_t primitive_flags = 0x1BE;         // Primitive::Flags / AnchoredCopy1
    uint64_t camera_rotation = 0xC0;          // Camera::Rotation / Camera::CFrame
    uint64_t health = 0x184;                  // Humanoid::Health
    uint64_t max_health = 0x1A0;              // Humanoid::MaxHealth
    uint64_t world_primitives = 0x320;        // World::PrimitiveList
    uint64_t job_id = 0x108;                  // DataModel::JobId
    uint64_t task_scheduler_ptr = 0x939D8E8;  // Pointers::TaskScheduler / TaskScheduler::Pointer
    uint64_t ts_job_start = 0xC8;             // TaskScheduler::JobStart
    uint64_t ts_job_end = 0xD0;               // TaskScheduler::JobEnd
    uint64_t ts_job_name = 0x18;              // TaskScheduler::JobName
    uint64_t render_job_fdm = 0x38;           // RenderJob::FakeDataModel
    uint64_t render_job_real = 0x1F8;         // FakeDataModel::RealDataModel / FakeDataModelToRealDataModel
    uint64_t visual_engine_ptr = 0x8E87878;   // offsets.txt / offsets (1).h : VisualEngine::Pointer
    uint64_t visual_engine_fdm = 0xAF0;       // VisualEngine::FakeDataModel
    std::string version = "version-c1f9d027352b4852";

    void apply_json(const std::string& json);
};

// Downloads https://www.rbxoffsets.com/offsets.json and applies it. It writes
// the passed object from a worker thread, so readers copy it under this lock.
bool load_remote_offsets(Offsets& offsets, int timeout_ms = 6000);

extern std::mutex g_offsets_lock;

} // namespace af
