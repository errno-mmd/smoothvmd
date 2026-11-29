// VMDモーションを平滑化する

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "interpolate.h"
#include "smoothvmd.h"

namespace {

std::vector<double> gaussian_weights(float fps, std::size_t sample_count)
{
  const double pi = std::acos(-1.0);
  const double cutoff_hz = 5.0;
  // 連続時間ガウシアンの振幅が 5 Hz で約 -3 dB になる標準偏差。
  const double sigma = fps * std::sqrt(std::log(2.0)) / (2.0 * pi * cutoff_hz);
  // 通常は ±4σ。短いトラックではトラック長までに制限する。
  const auto radius = static_cast<std::size_t>(
      std::min(std::ceil(4.0 * sigma), static_cast<double>(sample_count)));
  std::vector<double> weights(2 * radius + 1, 1.0);
  double sum = 1.0;
  for (std::size_t distance = 1; distance <= radius; ++distance) {
    const double scaled = distance / sigma;
    const double weight = std::exp(-0.5 * scaled * scaled);
    weights[radius - distance] = weight;
    weights[radius + distance] = weight;
    sum += 2.0 * weight;
  }
  for (double& weight : weights) {
    weight /= sum;
  }
  return weights;
}

// 端のサンプルを含めて折り返す。窓半径はトラック長以下。
std::size_t reflected_index(std::int64_t index, std::int64_t size)
{
  if (index < 0) {
    return -index - 1;
  }
  if (index >= size) {
    return 2 * size - index - 1;
  }
  return index;
}

}  // namespace

void smooth_bone_frame(vector<VMD_Frame>& fv, float fps, bool bezier)
{
  if (fv.empty()) {
    return;
  }
  std::sort(fv.begin(), fv.end());
  fv = fill_bone_frame(fv, bezier);
  if (fv.size() < 2) {
    return;
  }

  const auto weights = gaussian_weights(fps, fv.size());
  const auto radius = static_cast<std::int64_t>(weights.size() / 2);
  const auto size = static_cast<std::int64_t>(fv.size());
  auto smoothed = fv;
  for (std::int64_t i = 0; i < size; ++i) {
    const auto& center = fv[i].rotation;
    Eigen::Vector3d position = Eigen::Vector3d::Zero();
    Eigen::Vector4d rotation = Eigen::Vector4d::Zero();
    for (std::int64_t offset = -radius; offset <= radius; ++offset) {
      const auto& neighbor = fv[reflected_index(i + offset, size)];
      const double weight = weights[offset + radius];
      position += weight * neighbor.position.cast<double>();
      // q と -q は同じ回転なので、窓の中心と同じ半球にそろえる。
      const double sign = center.dot(neighbor.rotation) < 0 ? -1.0 : 1.0;
      rotation += (sign * weight) * neighbor.rotation.coeffs().cast<double>();
    }
    smoothed[i].position = position.cast<float>();
    if (rotation.squaredNorm() > 0.0) {
      smoothed[i].rotation.coeffs() = rotation.normalized().cast<float>();
    }
  }
  fv.swap(smoothed);
}

void smooth_morph_frame(vector<VMD_Morph>& mv, float fps)
{
  if (mv.empty()) {
    return;
  }
  std::sort(mv.begin(), mv.end());
  mv = fill_morph_frame(mv);
  if (mv.size() < 2) {
    return;
  }

  const auto weights = gaussian_weights(fps, mv.size());
  const auto radius = static_cast<std::int64_t>(weights.size() / 2);
  const auto size = static_cast<std::int64_t>(mv.size());
  auto smoothed = mv;
  for (std::int64_t i = 0; i < size; ++i) {
    double value = 0.0;
    for (std::int64_t offset = -radius; offset <= radius; ++offset) {
      value += weights[offset + radius] * mv[reflected_index(i + offset, size)].weight;
    }
    smoothed[i].weight = std::max(0.0, std::min(1.0, value));
  }
  mv.swap(smoothed);
}
