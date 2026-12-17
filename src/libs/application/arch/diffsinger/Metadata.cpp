#include "Metadata.h"

#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include <dssparchdiffsinger/Factory.h>
#include <dssparchdiffsinger/SynthesisContext.h>

namespace dssp::arch_diffsinger {
    namespace {
        arch::AST number(double value) { return arch::AST{value}; }

        arch::AST op(std::string name, std::vector<arch::AST> operands = {}) { return arch::AST{arch::AST::Operation{std::move(name), std::move(operands)}}; }

        arch::AST x() { return op("x"); }

        arch::AST signedAxis() { return op("-", {op("*", {number(2), x()}), number(1)}); }

        arch::AST powerCurve(arch::AST value, double power) { return op("-", {number(1), op("pow", {op("-", {number(1), std::move(value)}), number(power)})}); }

        arch::ParameterDefinition parameter(std::string id, std::string title, double value, arch::FillMode fill, bool fallback, arch::AST mapping, arch::AST inverse, std::string suffix = {}, bool baseline = false, unsigned decimals = 3) {
            return {
                std::move(id),
                std::move(title),
                value,
                arch::ParameterPresentation{baseline, value, fill, fallback, std::move(mapping), std::move(inverse), {}, std::move(suffix), decimals}
            };
        }

        Json::Value archExtraSchema(const SynthesisOptions &options, const std::map<std::string, std::string> &text) {
            Json::Value schema(Json::objectValue);
            schema["$schema"] = "https://json-schema.org/draft/2020-12/schema";
            schema["type"] = "object";
            schema["title"] = text.at("schemaArchExtraTitle");
            schema["description"] = text.at("schemaArchExtraDescription");
            auto &properties = schema["properties"];
            properties = Json::Value(Json::objectValue);

            auto &steps = properties["steps"];
            steps = Json::Value(Json::objectValue);
            steps["type"] = "object";
            steps["title"] = text.at("schemaStepsTitle");
            steps["description"] = text.at("schemaStepsDescription");
            auto &stepProperties = steps["properties"];
            stepProperties = Json::Value(Json::objectValue);
            const auto stepSchema = [](std::int64_t defaultValue, const std::string &title, const std::string &description) {
                Json::Value entry(Json::objectValue);
                entry["type"] = "integer";
                entry["title"] = title;
                entry["description"] = description;
                entry["minimum"] = 1;
                entry["default"] = static_cast<Json::Int64>(defaultValue);
                return entry;
            };
            stepProperties["pitch"] = stepSchema(options.steps.pitch, text.at("schemaStepsPitchTitle"), text.at("schemaStepsPitchDescription"));
            stepProperties["variance"] = stepSchema(options.steps.variance, text.at("schemaStepsVarianceTitle"), text.at("schemaStepsVarianceDescription"));
            stepProperties["acoustic"] = stepSchema(options.steps.acoustic, text.at("schemaStepsAcousticTitle"), text.at("schemaStepsAcousticDescription"));

            auto &depth = properties["depth"];
            depth = Json::Value(Json::objectValue);
            depth["type"] = "number";
            depth["title"] = text.at("schemaDepthTitle");
            depth["description"] = text.at("schemaDepthDescription");
            depth["minimum"] = 0;
            depth["maximum"] = 1;
            depth["default"] = static_cast<double>(options.depth);
            return schema;
        }
    }

    arch::CatalogResult<arch::ArchitectureMetadata> architectureMetadata(const arch::CatalogOptions &display, const localization::Catalog &translations) {
        using arch::FillMode;
        std::map<std::string, std::string> text;
        for (const auto key : {
                 "architecture",
                 "pitch",
                 "expressiveness",
                 "energy",
                 "breathiness",
                 "voicing",
                 "tension",
                 "mouth_opening",
                 "gender",
                 "velocity",
                 "tone_shift",
                 "unitCent",
                 "unitDecibel",
                 "schemaArchExtraTitle",
                 "schemaArchExtraDescription",
                 "schemaStepsTitle",
                 "schemaStepsDescription",
                 "schemaStepsPitchTitle",
                 "schemaStepsPitchDescription",
                 "schemaStepsVarianceTitle",
                 "schemaStepsVarianceDescription",
                 "schemaStepsAcousticTitle",
                 "schemaStepsAcousticDescription",
                 "schemaDepthTitle",
                 "schemaDepthDescription",
             }) {
            auto translated = translations.text(key, display.acceptLanguage);
            if (!translated) {
                return fail<arch::CatalogErrors>(arch::OperationError("Cannot localize DiffSinger parameter metadata", translated.error().clone()));
            }
            text.emplace(key, std::move(*translated));
        }

        arch::ArchitectureMetadata result{std::string(Id), text.at("architecture"), {}, Json::Value(Json::objectValue), std::nullopt};
        const SynthesisOptions options;
        result.defaultArchExtra["steps"]["pitch"] = options.steps.pitch;
        result.defaultArchExtra["steps"]["variance"] = options.steps.variance;
        result.defaultArchExtra["steps"]["acoustic"] = options.steps.acoustic;
        result.defaultArchExtra["depth"] = options.depth;
        result.archExtraSchema = archExtraSchema(options, text);

        result.parameters.reserve(10);
        result.parameters.push_back(parameter("pitch", text.at("pitch"), 0, FillMode::No, false, op("*", {number(12800), x()}), op("/", {x(), number(12800)}), text.at("unitCent")));
        result.parameters.push_back(parameter("expressiveness", text.at("expressiveness"), 1, FillMode::Bottom, true, x(), x()));
        for (const auto id : {"energy", "breathiness", "voicing"}) {
            result.parameters.push_back(parameter(id, text.at(id), 1, FillMode::Bottom, false, op("*", {number(-96), op("pow", {op("-", {number(1), x()}), number(0.8)})}), op("-", {number(1), op("pow", {op("/", {op("-", {number(0), x()}), number(96)}), number(1.25)})}), text.at("unitDecibel")));
        }

        auto tension = op("*", {number(10), op("sign", {signedAxis()}), powerCurve(op("abs", {signedAxis()}), 0.7)});
        auto inverseTension = op("+", {number(0.5), op("*", {number(0.5), op("sign", {x()}), powerCurve(op("/", {op("abs", {x()}), number(10)}), 1.0 / 0.7)})});
        result.parameters.push_back(parameter("tension", text.at("tension"), 0.5, FillMode::Bottom, false, std::move(tension), std::move(inverseTension)));
        result.parameters.push_back(parameter("mouth_opening", text.at("mouth_opening"), 0, FillMode::Bottom, false, x(), x()));
        result.parameters.push_back(parameter("gender", text.at("gender"), 0.5, FillMode::Baseline, true, signedAxis(), op("/", {op("+", {x(), number(1)}), number(2)}), {}, true));
        result.parameters.push_back(parameter("velocity", text.at("velocity"), 0.5, FillMode::Baseline, true, op("pow", {number(2), signedAxis()}), op("/", {op("+", {op("/", {op("ln", {x()}), op("ln", {number(2)})}), number(1)}), number(2)}), {}, true));
        result.parameters.push_back(parameter("tone_shift", text.at("tone_shift"), 0.5, FillMode::Baseline, true, op("-", {op("*", {number(2400), x()}), number(1200)}), op("/", {op("+", {x(), number(1200)}), number(2400)}), text.at("unitCent"), true, 0));
        return result;
    }
}
