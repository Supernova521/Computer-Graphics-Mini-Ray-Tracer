// ============================================================================
//  tools/export_hand_mesh.cpp  —— 一次性把 Hand.fbx 导出为自有二进制网格
// ============================================================================
//  用途
//  ---------------------------------------------------------------------------
//  assets/Hand.fbx 是带骨骼的 FBX。本工程只把它当作**静态三角网格**
//  做第 3 步的接入测试与第 7 步的规模实验，因此：
//      1. 用 third_party/lib/assimp.dll 的 C API 读入 FBX；
//      2. 打开 aiProcess_PreTransformVertices，把节点变换烘焙进顶点；
//      3. 打开 aiProcess_Triangulate / aiProcess_GenSmoothNormals；
//      4. 把所有子网格合并成一个顶点/索引数组；
//      5. 写出 rt/mesh.h 约定的 RTMESH1 格式。
//
//  这样最终渲染器就不再依赖 assimp，也不会在运行期解析 677KB 的 FBX。
//
//  构建（示例，见 scripts/build.ps1）：
//      g++ -std=c++17 -O2 -Ithird_party tools/export_hand_mesh.cpp \
//          third_party/lib/assimp.dll -o build/export_hand_mesh.exe
//  运行：
//      build/export_hand_mesh.exe assets/Hand.fbx assets/hand_static.mesh
// ============================================================================

#include <assimp/cimport.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// 与 rt/mesh.h 完全一致的文件头；这里重复定义以保持工具独立、不引入 GLM。
static constexpr char kMagic[8] = {'R', 'T', 'M', 'E', 'S', 'H', '1', '\0'};

struct Vec3 {
  float x, y, z;
};
struct Vec2 {
  float x, y;
};

// 把 assimp 的 aiVector3D 转成普通 float 三元组。
static Vec3 toVec3(const aiVector3D &v) { return Vec3{v.x, v.y, v.z}; }

int main(int argc, char **argv) {
  if (argc < 3) {
    std::printf("usage: %s <input.fbx> <output.mesh>\n", argv[0]);
    return 1;
  }
  const std::string inputPath = argv[1];
  const std::string outputPath = argv[2];

  // -------------------------------------------------------------------------
  //  1. 用 assimp 读取 FBX
  // -------------------------------------------------------------------------
  //  aiProcess_PreTransformVertices：
  //      把节点层级中的平移/旋转/缩放烘焙到网格顶点，输出世界空间坐标；
  //      对本工程“静态手”足够，且避免运行期再算骨骼/节点变换。
  //  aiProcess_Triangulate：把四边形/多边形拆成三角形；
  //  aiProcess_GenSmoothNormals：若原文件缺法线则生成平滑法线；
  //  aiProcess_JoinIdenticalVertices：合并重复顶点，减少规模。
  const unsigned int flags =
      aiProcess_Triangulate | aiProcess_PreTransformVertices |
      aiProcess_GenSmoothNormals | aiProcess_JoinIdenticalVertices |
      aiProcess_SortByPType;

  const aiScene *scene = aiImportFile(inputPath.c_str(), flags);
  if (!scene) {
    std::printf("assimp import failed: %s\n", aiGetErrorString());
    return 2;
  }

  std::printf("loaded %s: meshes=%u materials=%u\n", inputPath.c_str(),
              scene->mNumMeshes, scene->mNumMaterials);

  // -------------------------------------------------------------------------
  //  2. 合并所有三角网格
  // -------------------------------------------------------------------------
  std::vector<Vec3> positions;
  std::vector<Vec3> normals;
  std::vector<Vec2> uvs;
  std::vector<uint32_t> indices;

  for (unsigned int m = 0; m < scene->mNumMeshes; ++m) {
    const aiMesh *mesh = scene->mMeshes[m];
    if (!(mesh->mPrimitiveTypes & aiPrimitiveType_TRIANGLE)) {
      continue;
    }

    // 记录合并前的顶点偏移，面索引要加上它。
    const uint32_t vertexOffset = static_cast<uint32_t>(positions.size());

    for (unsigned int v = 0; v < mesh->mNumVertices; ++v) {
      positions.push_back(toVec3(mesh->mVertices[v]));
      if (mesh->mNormals) {
        normals.push_back(toVec3(mesh->mNormals[v]));
      } else {
        normals.push_back(Vec3{0.0f, 0.0f, 0.0f});
      }
      if (mesh->mTextureCoords[0]) {
        uvs.push_back(Vec2{mesh->mTextureCoords[0][v].x,
                           mesh->mTextureCoords[0][v].y});
      } else {
        uvs.push_back(Vec2{0.0f, 0.0f});
      }
    }

    for (unsigned int f = 0; f < mesh->mNumFaces; ++f) {
      const aiFace &face = mesh->mFaces[f];
      if (face.mNumIndices != 3) {
        continue;  // 理论上 aiProcess_Triangulate 后都是三角形
      }
      for (unsigned int k = 0; k < 3; ++k) {
        indices.push_back(vertexOffset + face.mIndices[k]);
      }
    }

    std::printf("  mesh[%u] '%s': vertices=%u faces=%u\n", m,
                mesh->mName.data ? mesh->mName.data : "", mesh->mNumVertices,
                mesh->mNumFaces);
  }

  if (positions.empty() || indices.empty()) {
    std::printf("no triangle geometry found\n");
    aiReleaseImport(scene);
    return 3;
  }

  // 打印世界空间包围盒（PreTransform 后），方便在场景里决定缩放/摆放。
  Vec3 bmin{1e30f, 1e30f, 1e30f};
  Vec3 bmax{-1e30f, -1e30f, -1e30f};
  for (const Vec3 &p : positions) {
    bmin.x = std::min(bmin.x, p.x);
    bmin.y = std::min(bmin.y, p.y);
    bmin.z = std::min(bmin.z, p.z);
    bmax.x = std::max(bmax.x, p.x);
    bmax.y = std::max(bmax.y, p.y);
    bmax.z = std::max(bmax.z, p.z);
  }
  std::printf("bounds: min=(%.4f %.4f %.4f) max=(%.4f %.4f %.4f)\n", bmin.x,
              bmin.y, bmin.z, bmax.x, bmax.y, bmax.z);
  std::printf("triangles=%zu vertices=%zu\n", indices.size() / 3,
              positions.size());

  // -------------------------------------------------------------------------
  //  3. 写自有二进制格式
  // -------------------------------------------------------------------------
  FILE *out = std::fopen(outputPath.c_str(), "wb");
  if (!out) {
    std::printf("cannot open output: %s\n", outputPath.c_str());
    aiReleaseImport(scene);
    return 4;
  }

  const uint32_t vertexCount = static_cast<uint32_t>(positions.size());
  const uint32_t triangleCount = static_cast<uint32_t>(indices.size() / 3);

  std::fwrite(kMagic, 1, 8, out);
  std::fwrite(&vertexCount, sizeof(vertexCount), 1, out);
  std::fwrite(&triangleCount, sizeof(triangleCount), 1, out);
  std::fwrite(positions.data(), sizeof(Vec3), positions.size(), out);
  std::fwrite(normals.data(), sizeof(Vec3), normals.size(), out);
  std::fwrite(uvs.data(), sizeof(Vec2), uvs.size(), out);
  std::fwrite(indices.data(), sizeof(uint32_t), indices.size(), out);

  const bool ok = std::ferror(out) == 0;
  std::fclose(out);
  aiReleaseImport(scene);

  if (!ok) {
    std::printf("write failed\n");
    return 5;
  }
  std::printf("wrote %s\n", outputPath.c_str());
  return 0;
}
