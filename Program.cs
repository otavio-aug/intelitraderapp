using RedisQueueServer;
using StackExchange.Redis;

var builder = WebApplication.CreateBuilder(args);

string RedisConnection = builder.Configuration.GetSection("Redis:ConnectionString").Value ?? "localhost:6379";
builder.Services.AddSingleton<IConnectionMultiplexer>(ConnectionMultiplexer.Connect(RedisConnection));

builder.Services.AddOpenApi();

builder.Services.AddHostedService<RedisMessageWorker>();

var app = builder.Build();

if (app.Environment.IsDevelopment()) {
    app.MapOpenApi();
}

app.UseHttpsRedirection();       

app.MapGet("/", () => "Hello World!");

app.MapPost("/contacts", async(CreateContactRequest request, IConnectionMultiplexer redis) => {
    if (string.IsNullOrWhiteSpace(request.Name) || string.IsNullOrWhiteSpace(request.Number)) {
        return Results.BadRequest("Name and Number are required and must be valid.");
    }

    string commandId = Guid.NewGuid().ToString();
    NameValueEntry[] entries = 
    [
        new NameValueEntry("commandid", commandId),
        new NameValueEntry("name", request.Name),
        new NameValueEntry("number", request.Number),
        new NameValueEntry("requestedat", DateTimeOffset.UtcNow.ToUnixTimeMilliseconds())
    ];

    var db = redis.GetDatabase();
    RedisValue entryId = await db.StreamAddAsync("contacts:commands", entries);

    return Results.Accepted(value: new {
        commandId,
        streamEntryId = entryId.ToString(),
        name = request.Name,
        number = request.Number
    });
});

app.Run();

public sealed record CreateContactRequest(
    string Name,
    string Number);